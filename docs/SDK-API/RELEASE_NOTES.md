# HiFace 0.8.30

- Camera search supports an RGB liveness threshold and optional JPEG results. A failed liveness check no longer returns a matching identity.
- Search still covers all records in galleries with more than 50,000 entries. Inserts that would exceed the limit return a gallery capacity error.
- Fixed a premature success result from status queries when the database was busy during a commercial license update.
