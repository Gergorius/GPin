#include "update.h"
#include "steal.h"
#include "primitives.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nix/cmd/command.hh>
#include <nix/cmd/common-eval-args.hh>
#include <nix/expr/attr-set.hh>
#include <nix/expr/eval-gc.hh>
#include <nix/expr/eval-settings.hh>
#include <nix/expr/primops.hh>
#include <nix/expr/value.hh>
#include <nix/main/common-args.hh>
#include <nix/main/shared.hh>
#include <nix/store/store-api.hh>
#include <nix/store/store-open.hh>
#include <nix/util/args.hh>
#include <nix/util/config-global.hh>
#include <nix/util/exit.hh>
#include <nix/util/ref.hh>
#include <nix/util/source-path.hh>
#include <nix/util/types.hh>
#include <vector>

namespace gpin{

EXPORT_PRIVATE_MEMBER(getInnerAutoArgs, &nix::MixEvalArgs::autoArgs);

using nix::ref;
using nix::Strings;

static nix::PrimOp gpin_primop = nix::PrimOp{
	.name = "gpin",
	.arity = 0,
	.addTrace = false,
	.impl = &adaptToNix<mkLibrary>,
	.internal = false,
};

struct GPinCommand : virtual nix::RootArgs, virtual nix::StoreCommand, virtual nix::MixEvalArgs, virtual nix::MixCommonArgs{
	std::shared_ptr<nix::Store> evalStore;
	std::shared_ptr<EvalStateForUpdate> evalState;
	std::vector<std::string> targetFiles;
	std::string updaterName = "update";
	bool helpRequested = false;
	bool ignoreErrors = false;
	bool explicitBuiltinsGpin = false;

	GPinCommand(const std::string& programName);

	ref<nix::Store> getEvalStore(){
		if(!evalStore){
			evalStore = evalStoreUrl ? openStore(nix::StoreReference{*evalStoreUrl}) : getStore();
		}
		return ref<nix::Store>(evalStore);
	}
	ref<EvalStateForUpdate> getEvalState(){
		if(!evalState) {
			evalState = std::allocate_shared<EvalStateForUpdate>(traceable_allocator<EvalStateForUpdate>(), lookupPath, getEvalStore(), nix::fetchSettings, nix::evalSettings, getStore());
			evalState->repair = repair;
		}
		return ref<EvalStateForUpdate>(evalState);
	}
	virtual void run(ref<nix::Store>) override;
};

GPinCommand::GPinCommand(const std::string& programName) : MixCommonArgs(programName){
	expectArgs("files",&this->targetFiles);
	removeFlag("arg");
	removeFlag("argstr");
	removeFlag("arg-from-file");
	removeFlag("arg-from-stdin");
	addFlag({
		.longName = "enable-builtins-gpin",
		.description = "Enable the gpin builtin",
		.category = nix::miscCategory,
		.labels = {},
		.handler = {[&]{
			explicitBuiltinsGpin = true;
		}}
	});
	addFlag({
		.longName = "updater-name",
		.description = "Override the name of the updater attribute",
		.category = nix::miscCategory,
		.labels = {"name"},
		.handler = {[&](std::string name) {
			updaterName = std::move(name);
		}},
	});
	addFlag({
		.longName = "unsafe-output-errors",
		.description = "Output errors while rewriting instead of failing. Note that this produces nix files that cannot be parsed.",
		.category = nix::miscCategory,
		.labels = {},
		.handler = {[&]{
			ignoreErrors = true;
		}}
	});
	addFlag({
		.longName = "help",
		.description = "Show usage information.",
		.category = nix::miscCategory,
		.handler = {[this]() { this->helpRequested = true; }},
	});
}

void GPinCommand::run(ref<nix::Store>){
	if(!std::invoke(getInnerAutoArgs,*this).empty()){
		std::cerr << "Nice try, but autoargs are not accepted." << std::endl;
		throw nix::Exit(1);
	}
	if(helpRequested){
		std::cout << "Supported flags:\n";
		for(auto& flag : this->longFlags){
			std::cout << flag.second->longName << " ";
		}
		std::cout << std::endl;
		return;
	}
	if(explicitBuiltinsGpin || nix::evalSettings.enableNativeCode){
		nix::evalSettings.extraPrimOps.push_back(gpin_primop);
	}

	EvalStateForUpdate* state = getEvalState().operator->();

	state->ignoreErrors = ignoreErrors;
	state->updateSymbol = state->symbols.create(updaterName);

	decltype(auto) autoArgs = getAutoArgs(*state);
	
	if(!autoArgs->empty()){
		nix::Value* autoArg = state->allocValue();
		autoArg->mkAttrs(autoArgs);
		state->autoArgument = nix::allocRootValue(autoArg);
	}

	std::vector<nix::SourcePath> sourcePaths;

	if(targetFiles.empty()){

		std::string input = std::string(std::istreambuf_iterator<char>(std::cin),std::istreambuf_iterator<char>{});
		auto& info = state->loadString(state->rootPath("."), std::move(input), true);

		state->finishLoad();

		RewriteCache cache{*state};
		state->doRewrite(cache, std::cout, info);
		std::cout.flush();
	}else{
		for(std::string tf : targetFiles){
			state->loadFile(state->rootPath(tf));
		}

		state->finishLoad();

		struct pathPair{
			std::filesystem::path original;
			std::filesystem::path temp;
		};

		std::vector<pathPair> replaceTasks;

		try{
			bool hasSoftError = false;

			{
				RewriteCache cache{*state};
				for(auto& pairing : state->fileSources){
					const nix::SourcePath& sp = pairing.first;
					auto physicalPath = sp.getPhysicalPath();
					if(!physicalPath){
						std::cerr << "Error: could not resolve path for writing: " << sp.to_string() << std::endl;
						hasSoftError = true;
					}
					std::filesystem::path& originalPath = physicalPath.value();
					std::filesystem::path tempPath;
					uint32_t dc = 0;
					do{
						tempPath = originalPath;
						tempPath.replace_filename(tempPath.filename().string() + std::to_string(dc++) + ".tmp");
					}while(std::filesystem::exists(tempPath));
					std::ofstream output = std::ofstream(tempPath);
					replaceTasks.push_back({std::move(originalPath), std::move(tempPath)});
					state->doRewrite(cache, output, pairing.second);
					output.flush();
					output.close();
				}
			}

			if(hasSoftError){
				throw nix::Exit(1);
			}

			for(auto& p : replaceTasks){
				std::filesystem::rename(p.temp,p.original);
				p.temp.clear();
			}
		}catch(...){
			for(auto& p : replaceTasks){
				if(!p.temp.empty()){
					std::filesystem::remove(p.temp);
				}
			}
			throw;
		}
	}
}

void mainWrapped(int argc, char** argv){
	// nix::evalSettings.enableImportFromDerivation.setDefault(true); // Option: allow-import-from-derivation
	// nix::evalSettings.enableNativeCode.setDefault(true); // Option: allow-unsafe-native-code-during-evaluation
	
	GPinCommand command("gpin-update");

	command.parseCmdline(nix::argvToStrings(argc, argv));

	((nix::Command&)command).run();
}

}

int main(int argc, char ** argv){
	nix::initNix();
	nix::initGC();

	return nix::handleExceptions(argv[0], [&]() { gpin::mainWrapped(argc, argv); });
}

namespace{
	struct DaemonSettings : nix::Config{
		nix::Setting<nix::Strings> a{this,{"root"},"trusted-users",""};
		nix::Setting<nix::Strings> b{this,{"*"},"allowed-users",""};
	};
	DaemonSettings ds;
	nix::GlobalConfig::Register rds(&ds);
}