#!/bin/sh
find . -type f \( -name '*.user' -o -name '*.sdf' -o -name '*.ncb' -o -name '*.suo' \) -print -delete
find . -depth -type d \( -name x64 -o -name 'Generated Files' -o -name AppPackages -o -name BundleArtifacts \) -exec rm -rv {} \;
