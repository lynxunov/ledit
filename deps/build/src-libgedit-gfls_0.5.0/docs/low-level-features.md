libgedit-gfls :: low-level features
===================================

Done
----

Loading: provide a maximum number of bytes to read, and get a GBytes as a
result, knowing if it is truncated.

Loading: detect if there is a very long line in a UTF-8 string.

Split a GBytes into a list of chunks. Each chunk contains:
- a GBytes
- a boolean to tell if the GBytes is a valid UTF-8 string.
To isolate invalid chars.

Have a list of encodings.

To implement
------------

Loading: encoding auto-detection.

Loading: encoding conversion to UTF-8.

Loading: detect BOM.

Split very long lines (in UTF-8).
