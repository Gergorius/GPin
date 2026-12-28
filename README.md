
# `gpin-update`

Very simple nix expression updating.

`gpin-update` is a command line tool for rewriting nix files. Each file is updated only according to rules specified within that file in the form of *updater* nix expressions.

You give the command a list of nix files. It traverses the expression tree of each file and within each constant attribute set, for every declared attribute `x`, the value of `x` is replaced with the value of `update.x` provided that both exist. **The files are modified in-place.**

For example, the following expression:
```nix
{
	baba = 0;
	keke = 0;
	update.baba = 1 + 1;
	update.fofo = 2;
}
```
...will be rewritten to:
```nix
{
	baba = 2;
	keke = 0;
	update.baba = 1 + 1;
	update.fofo = 2;
}
```

`gpin-update` fully evaluates the replacement expression and converts it back to text. See [demo.nix](./demo.nix) for more examples.

First every relevant expression is evaluated and then the files are written. Each positional argument is a path to a file to update. If no files are specified, `gpin-update` reads a nix expression from the standard input and outputs the rewritten nix expression to the standard output.

`gpin-update` does its best to preserve the indentation style of the source. It never emits indented strings. (Dear nix developers: Please fix indented strings!)

Additionally there is support for overwriting the name of the attribute to be used as the updater with the `--updater-name` flag.

# `gpin-natives`

A natively generated attribute set containing various utilities including a stronger `tryEval` and the ability to retrieve (impure) error messages and build logs. Inside `gpin-update` it is available as `builtins.gpin` to **every nix file.** Otherwise, if the `--allow-unsafe-native-code-during-evaluation` flag is enabled it is available as the `natives` property of the `gpin-update` derivation. No documentation yet. See `mkLibraryImpl` in [primitives.cpp](./src/primitives.cpp) for available attributes.

If it wasn't already clear, the functions in this library are impure (in a functional programming sense) and **may contain security vulnerabilities.** I am not a cybersecurity expert. The best advice I can give is to be careful about which nix files are loaded by `gpin-update`.

The intended purpose is to allow determining the hash of a fixed output derivation that lacks the correct hash. (See [dhash.nix](./tests/input/dhash.nix)) After all it would be quite difficult to automatically rewrite FODs otherwise. But this also allows "unfixing" the FODs and extracting information from build failures.

# But... why?

This project aims to be a demonstration of how one might add "programmable channels" to nix. For example, it could be the case that a dependency has multiple mirrors and we want to be smart about which one to pin and update. Or maybe we want to always track the latest stable NixOS branch.

The idea of using nix itself as the language to write updaters in and writing the expression that performs the update inline seemed interesting enough for me to pursue. Now after doing this project I also realise some of it's drawbacks.
