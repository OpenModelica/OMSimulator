#!/bin/sh
# Write version.txt the way the version stage of the Jenkinsfile does, so the
# builds don't depend on git being usable from their shell.
set -e
git describe --tags --abbrev=7 --match='v*.*' --exclude='*-dev' | sed 's/-/.post/' > version.txt
cat version.txt
