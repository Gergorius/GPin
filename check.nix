let
	pins = import ./pins.nix;
	pkgs = pins.pkgs;
	pkgs-stable = pins.pkgs-stable;
	pkgs-dev = pins.pkgs-dev;
	concatMapAttrs = pkgs.lib.concatMapAttrs;
	build = import ./build.nix;

	attrsApp = l: r: concatMapAttrs (nl: vl: concatMapAttrs (nr: vr: {"${nl}-${nr}" = vl vr;}) r) l;

	callBuild = pkgs: stdenvName: outName: (pkgs.callPackage build { stdenv = pkgs.${stdenvName}; }).${outName};

	fullCombination = builtins.foldl' attrsApp { gpin = callBuild; } [
		{ unstable = pkgs; stable = pkgs-stable; dev = pkgs-dev; }
		{ gcc = "gccStdenv"; std = "stdenv"; clang = "clangStdenv"; }
		{ out = "out"; lib = "lib"; }
	];
in
	builtins.foldl' builtins.seq 0 [
		pkgs
		pkgs-stable
		pkgs-dev
		(pkgs.linkFarm "gpin-update-check" fullCombination)
	]
