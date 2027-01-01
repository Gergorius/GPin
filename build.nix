a@{ pkgs ? (import ./pins.nix).pkgs, lib ? pkgs.lib, ... }:
let
	fs = lib.fileset;
in (a.stdenv or pkgs.clangStdenv).mkDerivation (self: {
	name = "gpin";
	src = fs.toSource {
		root = ./.;
		fileset = fs.unions [ ./src ./CMakeLists.txt ./tests ./codegen.cmake ];
	};
	outputs = [ "out" "lib" ];
	nativeBuildInputs = with pkgs; [
		cmake
		nix.dev
		pkg-config
	];
	buildInputs = with pkgs.nix.libs; [
		nix-expr
		nix-cmd
	];
	GPIN_NIX_VERSION = pkgs.nix.version;
	doCheck = true;
	passthru = {

		natives = if builtins ? importNative then import (pkgs.writeTextFile {
			name = "gpin-natives.nix";
			text = "builtins.importNative ${self.finalPackage.lib}/lib/libgpin-natives.so \"gpin_lib\"";
		}).outPath else abort "gpin natives requires the --allow-unsafe-native-code-during-evaluation flag.";

		demo = self.finalPackage.stdenv.mkDerivation {
			name = "gpin-update-demo.nix";
			nativeBuildInputs = [ self.finalPackage ];
			src = fs.toSource {
				root = ./.;
				fileset = ./demo.nix;
			};
			buildCommand = "export NIX_STATE_DIR=$NIX_BUILD_TOP/nix-state; export NIX_LOG_DIR=$NIX_BUILD_TOP/nix-log; cp $src/demo.nix $out; gpin-update $out --unsafe-output-errors";
		};
	};
})