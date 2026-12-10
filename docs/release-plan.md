# v1.0.0 release procedure

Git holds source, report, derived tables and figures. The proposed GitHub Release holds separate final, pilot and earlier-results ZIPs. Names, sizes and hashes are in [release-assets.json](manifests/release-assets.json).

Verify the remote tip over authenticated SSH. Add the prepared commit by fast-forward or pull request, then tag the approved commit and upload all checked assets.

~~~powershell
git fetch origin main
git merge-base --is-ancestor origin/main HEAD
# Continue only if the ancestor check succeeds.
git push origin HEAD:main
git tag -a v1.0.0 -m "STM32 scheduling research dataset v1.0.0"
git push origin refs/tags/v1.0.0
~~~

On GitHub, create the v1.0.0 release from that tag. Attach the three ZIPs, the compiled report, and the SHA-256 list covering those four payloads. Run a read-only download and checksum check from a fresh checkout once the release is visible.
