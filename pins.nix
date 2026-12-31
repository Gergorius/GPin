rec {
	fetchRev = b: (builtins.fromJSON (builtins.readFile (builtins.fetchurl { url = "https://api.github.com/repos/NixOS/nixpkgs/commits/${b}"; }))).sha;

	memory = {
		nixos-unstable = "0a961f2ba865a8881a7689536f72d7a37a9b0c9b";
		nixos-stable = "02a9f7a576edafdffba565cbfd9fabf5996e88f6";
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