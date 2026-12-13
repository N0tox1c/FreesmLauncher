# Local profile edition: acceptance

Scope: launcher-owned local player profiles for lawful local play and servers that explicitly support offline identities. No remote login, account impersonation, or server-side authentication changes. Preserve game metadata, downloads, mod loaders and the existing explicit demo mode.

| Requirement | Implementation | Verification |
|---|---|---|
| Local nickname and stable UUID | implemented | Qt regression test added; execution pending |
| Local profile persistence without credentials | implemented | Qt regression test added; execution pending |
| Migration of existing offline profiles only | implemented | Qt regression test added; execution pending |
| Corrupt profile store preservation | implemented | Qt regression test added; execution pending |
| Profile selector accept/cancel and duplicate-name handling | implemented | manual UI test pending |
| Remote OAuth, Xbox, entitlement and profile setup modules removed | implemented | source/dependency review performed; compilation pending |
| Remote login and authentication settings removed | implemented | Qt UI review performed; runtime pending |
| Resource downloads independent of profile selection | existing normal/cached paths retained | cold/warm launch pending |
| Windows installable and portable distribution | existing upstream packaging retained | build and artifacts pending |
| Local multiplayer on explicitly configured offline server | client uses local identity; server unchanged | manual integration test pending |

## Release gates

- Build the fork with the upstream Build workflow or locally using the documented CMake preset.
- Run ctest, including LocalProfile.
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
