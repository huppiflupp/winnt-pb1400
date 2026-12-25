#!/bin/bash
# fetch-sources.sh: fetch the third-party trees at the tested revisions into ext/ and copy the files that stay out of this repository into place
set -e; cd "$(dirname "$0")/.."; mkdir -p ext
get() { [ -d ext/$1 ] || git clone https://github.com/$2/$1.git ext/$1; [ "$(git -C ext/$1 rev-parse HEAD)" = $3 ] || git -C ext/$1 checkout -q $3; }
get maciNTosh Wack0 f3ea80d8516cc0362ca017f1ee4c758d26af3149
get entii-for-workcubes Wack0 1619ca6763ba931f6453c438727a247f1220777b
get peppc Wack0 0345fd3a1b363bd3033e74228f2e0b089eb2fdd8
cp ext/entii-for-workcubes/halartx/source/nthal.h nt/hal/
cp ext/maciNTosh/arcunin/source/{ntfsboot,ntfsboot4,attrdef,ntfsmft,ntfsroot,applepatch}.inc arcfw/source/
