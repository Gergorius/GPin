let
	pins = import ./pins.nix;
in {
	pkgs ? pins.pkgs-stable,
}:
	pkgs.mkShell.override { stdenv = pkgs.clangStdenv; } {
		packages = with pkgs; [
			nix
			nix.src
			clang-tools
			lldb
		];
		buildInputs = with pkgs; [
			llvmPackages.bintools
		];
		inputsFrom = [
			(pkgs.callPackage ./build.nix { inherit pkgs; })
		];
		shellHook = ''
export NIX_LDFLAGS_x86_64_unknown_linux_gnu="-L${pkgs.clangStdenv.cc.libc}/lib -rpath,${pkgs.clangStdenv.cc.libc}/lib"
export NIX_DYNAMIC_LINKER_x86_64_unknown_linux_gnu="${pkgs.glibc}/lib/ld-linux-x86-64.so.2"
'';
	}