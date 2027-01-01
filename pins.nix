rec {
	updateGithubRevision = data:
		let
			repoId = builtins.head (builtins.match "https://github\\.com/([^/]+/[^/.]+).*" data.url);
			branch = data.ref;
			url = "https://api.github.com/repos/${repoId}/commits/${branch}";
		in
		{
			rev = (builtins.fromJSON (builtins.readFile (builtins.fetchurl { url = "https://api.github.com/repos/${repoId}/commits/${branch}"; }))).sha;
		};

	memory = {
		nixos-unstable = {
			url = "https://github.com/NixOS/nixpkgs";
			rev = "11059ad89cac3bcc4be50a035eeceb52e0545eec";
			ref = "nixos-unstable";
			update = updateGithubRevision;
		};
		nixos-stable = {
			url = "https://github.com/NixOS/nixpkgs";
			rev = "32495c760d5d963a175b0048d9447612acc3574f";
			ref = "nixos-26.11";
			update = updateGithubRevision;
		};
	};

	fetchRev = r: builtins.fetchGit { inherit (r) url rev; shallow = true; };

	pkgs = import (fetchRev memory.nixos-unstable) {};
	pkgs-stable = import (fetchRev memory.nixos-stable) {};
	pkgs-dev = import (fetchRev memory.nixos-unstable) {
		overlays = [
			(final: prev: { nix = final.nixVersions.latest; })
		];
	};
}