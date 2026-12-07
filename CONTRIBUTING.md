# Contributing

Questions and bugs go into an issue. Read the patent notice in the [README](README.md) first: this plugin is not part of urfd-ng, and building or using it is your decision.

## Pull requests

- `main` changes only through a pull request: no direct pushes, no force pushes.
- A pull request is merged when its checks pass: **build** on Linux with gcc (also under AddressSanitizer) and clang, on Linux arm64 and on macOS, **debian12-arm64** (Debian 12's GCC 12.2), **header** (`CodecPlugin.h` is the one of tcd) and **analyze** (CodeQL).
- One topic per pull request, with a commit message that says what changed and why.
- The plugin has its own version (`PLUGIN_VERSION` in `xombe_plugin.cpp`); the maintainer sets it for a release, also for a new xombe version, which `build-xombe.sh` pins.

## Signed commits

Every commit on `main` has to be signed (GitHub shows it as **Verified**). Signing with the SSH key you already use for GitHub:

```sh
git config --global gpg.format ssh
git config --global user.signingkey ~/.ssh/id_ed25519.pub
git config --global commit.gpgsign true
```

Then add the same public key on GitHub under **Settings > SSH and GPG keys > New SSH key** with the key type **Signing Key** (a key added for authentication only does not verify signatures).

Commits made before that, still unsigned on your branch, can be signed afterwards and pushed again:

```sh
git rebase --exec 'git commit --amend --no-edit -S' origin/main
git push --force-with-lease
```

## License

Contributions are under the license of this repository, the GNU General Public License v3 or later ([LICENSE](LICENSE)).
