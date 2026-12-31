# PengVIn (Linux x86-64)

Replace OWNER, REPO and BRANCH with the publisher’s catalog coordinates. Add `https://github.com/OWNER/REPO/tree/BRANCH` in Mod Browser → Sources. Refresh and install OStimGTA (prebuilt). Use the same source and Update for subsequent releases. This channel tracks the native port, not every Windows release.

The launcher replaces `mods/ostimgta` on update. The first run seeds `mods/.pengvin/data/ostimgta/OStimGTA` from the bundled base; existing packs are never overwritten. Keep OStimGTA.ini beside that persistent OStimGTA directory. To migrate a manual install, close the game, back up the old mod outside mods, copy its INI and OStimGTA folder into the empty persistent directory, then move the manual package out of mods before installing. Do not run install_pengvin.sh over a managed install.

## GitHub Actions

Merging the workflow into `main` triggers the first build. Subsequent pushes changing `pengvin/mod.toml` or the workflow rebuild it. For a same-version fix, run **Actions → PengVIn Mod Browser → Run workflow** on `main`. PRs and non-main pushes cannot publish. The build uses a fresh package directory, the pinned base below, and a unique run/attempt revision.

After the first successful publication, add the public repository URL itself in Sources (default branch `main`). The workflow uploads a separate Linux prerelease without changing Latest, downloads it anonymously, checks size and SHA-256, then pushes only `catalog.json` without force. Requires public releases, Actions enabled and permission for the job token to write contents and push to `main`. If a ruleset or concurrent push blocks the catalog commit, the previous catalog remains usable. Resolve the restriction and run the workflow again. The catalog-only push does not match the workflow paths.

## Manual publishing

Maintainers: run `bash package_pengvin.sh OWNER/REPO BRANCH 1` (increment the last number for another build of the same upstream version) with GCC, Python 3.11+, Pillow and NumPy, copy `dist/pengvin/catalog.json` to the root of the catalog branch, and publish the named tarball unchanged at the catalog tag. The base comes from OStimNG revision 7741d7d5e58d939aab128d28ae200de1f2716b4c via install_pengvin.sh. No installed user files are packaging inputs.