rec {
	fetchRev = b: (builtins.fromJSON (builtins.readFile (builtins.fetchurl { url = "https://api.github.com/repos/NixOS/nixpkgs/commits/${b}"; }))).sha;

	memory = {
		nixos-unstable = "08188e72276848880a783b2a36619fe3766f3173";
		nixos-stable = "c0e0185d28c3e3e945c9a937dc59cc1f7ea5c684";
	};

	update.memory = {
		nixos-unstable = fetchRev "nixos-unstable";
		nixos-stable = fetchRev "nixos-26.11";
	};

	importRev = r: import (builtins.fetchGit { url = "https://github.com/NixOS/nixpkgs"; rev = r; shallow = true; });

	pkgs = importRev memory.nixos-unstable {};
	pkgs-stable = importRev memory.nixos-stable {};
	pkgs-dev = importRev memory.nixos-unstable {};
}