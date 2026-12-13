# Local profile edition: acceptance

Scope: launcher-owned local player profiles for lawful local play and servers that explicitly support offline identities. No remote login, account impersonation, or server-side authentication changes. Preserve game metadata, downloads, mod loaders and the existing explicit demo mode.

| Requirement | Implementation | Verification |
|---|---|---|
| Local nickname and stable UUID | implemented | Qt regression test added; execution pending |
| Local profile persistence without credentials | implemented | Qt regression test added; execution pending |
| Migration of existing offline profiles only | implemented | Qt regression test added; execution pending |
| Corrupt profile store preservation | implemented | Qt regression test added; execution pending |
| Profile lifetime across normal and cached-resource launch | implemented | Qt regression test added; integration pending |
| Source-only regression guard | implemented | runnable separately from Qt |
| Profile selector accept/cancel and duplicate-name handling | implemented | manual UI test pending |
| Remote OAuth, Xbox, entitlement and profile setup modules removed | implemented | source/dependency review performed; compilation pending |
| Remote login and authentication settings removed | implemented | Qt UI review performed; runtime pending |
| Resource downloads independent of profile selection | existing normal/cached paths retained | cold/warm launch pending |
| Windows installable and portable distribution | existing upstream packaging retained | build and artifacts pending |
| Local multiplayer on explicitly configured offline server | client uses local identity; server unchanged | manual integration test pending |

## Evidence recorded during source review

- Revision `1c0be30ab880c5b42ff29877725ea6499a8dc56e`: recursive Git tree contains 2,326 entries; response was not truncated. No removed authentication modules or dialogs remain in the audited source paths.
- At that revision, every literal .cpp/.h/.ui/.qrc path listed in launcher/CMakeLists.txt resolved to an existing Git tree entry; Qt NetworkAuth is not linked. This is a path consistency check, not a CMake configure or C++ compile.
- Independent Python standard-library computation of the Java-compatible name-based UUID for Steve matched the regression fixture: `5627dd98e6be3c21b8a8e92344183641`. This is a reference-vector check, not execution of the C++ test.
- GitHub Actions reported no runs for the previously checked head. Local git ls-remote failed with DNS resolution for github.com; Qt6Core and Qt build tools were not found in the local environment.
- Remaining build and runtime gates are pending. Do not treat source review as test execution.

## Release gates

- Build the fork with the upstream Build workflow or locally using the documented CMake preset.
- Run the source-only guard from the repository root: `cmake -DSOURCE_ROOT=. -P tests/LocalProfileSourceGuard.cmake`.
- Run ctest, including LocalProfile and LocalProfileSourceGuard.
- Start from an empty launcher data directory and create a local profile. Restart and confirm nickname, UUID and default profile persist.
- Import an existing offline profile from the old accounts.json; confirm online accounts are ignored and the original file is untouched.
- Verify selecting a profile with no default returns an accepted result, while cancel aborts the launch; verify duplicates and control characters are rejected.
- Corrupt a copy of local-accounts.json, restart, and verify that neither automatic nor explicit saves overwrite the unreadable file.
- Check normal launch downloads and cached-only launch on an installed copy.
- Check Vanilla and each supported mod loader on a legitimately available installation.
- Connect two distinct local profiles to a trusted local server configured by its administrator to permit offline identities. Do not expose such a server publicly.
- Verify that a server requiring authenticated identities still rejects local-only profiles.
- Build, install and test Windows installer and portable packages.

Do not label the complete product DONE or VERIFIED without evidence for the applicable gates.
