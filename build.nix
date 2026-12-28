a@{ pkgs ? (import ./pins.nix).pkgs, lib ? pkgs.lib, ... }:
let
	fs = lib.fileset;
in (a.stdenv or pkgs.clangStdenv).mkDerivation (finalAttrs: {
	name = "gpin";
	src = fs.toSource {
		root = ./.;
		fileset = fs.unions [ ./src ./CMakeLists.txt ./tests ];
	};
	nativeBuildInputs = with pkgs; [
		cmake
		nix.dev
		pkg-config
	];
	buildInputs = with pkgs.nix.libs; [
		nix-expr
		nix-cmd
	];
	doCheck = true;
	passthru.${if builtins ? importNative then "natives" else null} = import (pkgs.writeTextFile {
		name = "gpin-natives.nix";
		text = "builtins.importNative ${finalAttrs.finalPackage.out}/bin/libgpin-natives.so \"gpin_lib\"";
	}).outPath;
})