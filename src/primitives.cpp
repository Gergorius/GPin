
#include <dlfcn.h>
#include <exception>
#include <gc/gc_allocator.h>
#include <nix/cmd/get-build-log.hh>
#include <nix/expr/attr-set.hh>
#include <nix/expr/eval-error.hh>
#include <nix/expr/eval.hh>
#include <nix/expr/primops.hh>
#include <nix/expr/symbol-table.hh>
#include <nix/expr/value.hh>
#include <nix/expr/value/context.hh>
#include <nix/store/build-result.hh>
#include <nix/store/derivations.hh>
#include <nix/store/path.hh>
#include <nix/util/error.hh>
#include <nix/util/file-system.hh>
#include <nix/util/fmt.hh>
#include <nix/util/hash.hh>
#include <nix/util/os-string.hh>
#include <nix/util/pos-idx.hh>
#include <nix/util/source-path.hh>
#include <nix/util/types.hh>
#include <nix/util/users.hh>
#include <nix/util/processes.hh>
#include <nix/util/util.hh>

#include "steal.h"
#include "primitives.h"

EXPORT_PRIVATE_MEMBER(getFormat,&nix::HintFmt::fmt);

extern "C" void gpin_lib(EvalState& state, Value& v);

namespace gpin{

using nix::EvalState;
using nix::Value;

static void getErrorMessage(EvalState& state, const nix::PosIdx& pos, Value& v, Value* err){
	try{
		if(err->isFailed()){
			std::rethrow_exception(err->failed().exRef->ex);
		}else{
			state.forceValue(*err, pos);
		}
		v.mkNull();
	}catch(const nix::Error& e){
		v.mkString(e.message(), state.mem);
	}
}

GPIN_PRIMOP(getErrorMessage);

static void tryEval(EvalState& state, const nix::PosIdx& pos, Value& v, Value* a){
	if(!a->isFailed()){
		nix::MaintainCount trylevel(state.trylevel);
		try{
			state.forceValue(*a, pos);
		}catch(const nix::Error&){}
	}
	v.mkBool(!a->isFailed());
}

GPIN_PRIMOP(tryEval);

static void getBuildLog(EvalState& state, const nix::PosIdx& pos, Value& v, Value* path){
	nix::NixStringContext context;
	nix::StorePath sp = state.coerceToStorePath(pos, *path, context, "while evaluating the argument to 'getBuildLog'");
	v.mkString(nix::fetchBuildLog(state.store, sp, sp.to_string()), state.mem);
}

GPIN_PRIMOP(getBuildLog);

static void getDllPath(EvalState& state, const nix::PosIdx& pos, Value& v, Value* dummy){
	Dl_info info;
	if(dladdr(reinterpret_cast<void*>(&gpin_lib), &info)){
		v.mkString(info.dli_fname, state.mem);
	}else{
		v.mkNull();
	}
}

GPIN_PRIMOP(getDllPath);

static void mkLibraryImpl(nix::EvalState& state, Value& v, bool isGPinUpdate){
	nix::BindingsBuilder builder = state.buildBindings(0x10);
	nix::SymbolTable& symbols = state.symbols;

	// These functions are really not designed to be used directly. The plan is to eventually make a wrapper library.

#define ATTR(name,value) builder.push_back({symbols.create(name), value})

	// True if this is the "builtins.gpin" defined by gpin-update.
	ATTR("isUpdater", state.getBool(isGPinUpdate));

	// Evaluates the argument. If it produces an error, returns false. Otherwise returns true. This catches most errors.
	ATTR("tryEval", &vop_tryEval);

	// Returns the error message produced by the argument as a string. Returns null if the argument is not an error.
	ATTR("getErrorMessage",&vop_getErrorMessage);

	// Returns the build log of the argument (which must be coercible to a drv path) as a string. This does NOT build it.
	ATTR("getBuildLog",&vop_getBuildLog);

	// Path to the shared library which exported this. Determined lazily.
	ATTR("path",allocValue(state,mkApp(&vop_getDllPath, &Value::vNull)));

	v.mkAttrs(builder);
}

void mkLibrary(nix::EvalState& state, Value& v){
	mkLibraryImpl(state, v, true);
}

}

extern "C" void gpin_lib(EvalState& state, Value& v){
	gpin::mkLibraryImpl(state, v, false);
}
