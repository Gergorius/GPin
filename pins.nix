rec {
	memory.pkgs = {
		url = "https://github.com/NixOS/nixpkgs";
		rev = "0e38b80e89954d74990f056730ca713b6d95cdd6";
		shallow = true;
		update.rev = (builtins.fromJSON (builtins.readFile (builtins.fetchurl { url = "https://api.github.com/repos/NixOS/nixpkgs/commits/nixos-unstable"; }))).sha;
	};

	memory.pkgs-stable = {
		url = "https://github.com/NixOS/nixpkgs";
		rev = "0e38b80e89954d74990f056730ca713b6d95cdd6";
		shallow = true;
#		update.rev = (builtins.fromJSON (builtins.readFile (builtins.fetchurl { url = "https://api.github.com/repos/NixOS/nixpkgs/commits/nixos-26.05"; }))).sha;
	};
	pkgs = import (builtins.fetchGit { inherit (memory.pkgs) url rev shallow; }) {};
	pkgs-stable = import (builtins.fetchGit { inherit (memory.pkgs-stable) url rev shallow; }) {};
}