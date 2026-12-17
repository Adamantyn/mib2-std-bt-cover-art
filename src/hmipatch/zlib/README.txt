zlib 1.3.1 (https://www.zlib.net/), unchanged files, only the part that packs data ("deflate"):
deflate.c deflate.h trees.c trees.h zutil.c zutil.h zconf.h zlib.h.  Licence: the zlib licence, see the top of zlib.h.
Built with -DZ_SOLO (no library calls of its own).  Used by hmipatch through ../zpack.c to put changed zip entries
back packed, in the same form the unit's own file has.
