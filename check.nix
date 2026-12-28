let
	pins = import ./pins.nix;
	pkgs = pins.pkgs;
	pkgs-stable = pins.pkgs-stable;
	pkgs-dev = pins.pkgs-dev;
	build = import ./build.nix;
in
	builtins.foldl' builtins.seq 0 [
		pkgs
		pkgs-stable
		pkgs-dev
		(pkgs.linkFarm "gpin-update-check" {
			"pkgs-clang"        = pkgs.callPackage build {};
			"pkgs-dev-clang"    = pkgs-dev.callPackage build {};
			"pkgs-stable-clang" = pkgs-stable.callPackage build {};
			"pkgs-gcc"          = pkgs.callPackage build { stdenv = pkgs.stdenv; };
			"pkgs-dev-gcc"      = pkgs-dev.callPackage build { stdenv = pkgs-dev.stdenv; };
			"pkgs-stable-gcc"   = pkgs-stable.callPackage build { stdenv = pkgs-stable.stdenv; };
		})
	]
