#!/usr/bin/env python3
"""Cover patch for ANY chip read of a UGZZF module with firmware C300 (program area identical to ours).
usage: patch_c300.py READ.bin OUT.bin
Takes the changes stock -> v3 from our own two images, checks that READ has the stock bytes at every changed
place and that the whole program area equals ours, then writes OUT = READ + changes. The module's own settings
(address, pairings: areas outside the program) stay as they are in READ. Nothing else is touched."""
import sys, os, hashlib
H = os.path.dirname(os.path.abspath(__file__))
stock = open(os.path.join(H, 'write3', 'module_stock.bin'), 'rb').read()
v3 = open(os.path.join(H, 'write3', 'module_cover_v3.bin'), 'rb').read()
rd = open(sys.argv[1], 'rb').read()
if len(rd) != len(stock): sys.exit('ERROR: not an 8 MB read')
LO, HI = 0x10000, 0x380000
ch = [i for i in range(len(stock)) if stock[i] != v3[i]]
if not all(LO <= i < HI for i in ch): sys.exit('ERROR: internal: a change lies outside the program area')
if rd[LO:HI] != stock[LO:HI]: sys.exit('ERROR: program area is not firmware C300 as known (other version or already patched). Nothing written.')
out = bytearray(rd)
for i in ch: out[i] = v3[i]
open(sys.argv[2], 'wb').write(out)
print('OK: %d bytes changed in the program area, settings kept. sha256 %s' % (len(ch), hashlib.sha256(out).hexdigest()))
