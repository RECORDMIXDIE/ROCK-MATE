# ROCK-MATE installers (CI output, not source)

One folder per source commit: the logs (MANIFEST.txt, the install evidence, snapshots) and the package
ONLY when every required check of the build passed (otherwise NO_PACKAGE.txt). latest/<branch>.txt names the
folder of the newest build of that branch, its result and its package (or NONE).
Ad hoc signed, not notarised, not verified in a DAW by CI. A package named ..._ROUTE_TEST.pkg is NOT FOR THE USER.
