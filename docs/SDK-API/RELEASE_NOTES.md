# HiFace 0.8.41

- The face database now supports deleting multiple IDs, deleting a group and clearing all features. Cache refresh across connections and clearing the gallery have been optimized.
- Updated SQLite to 3.55.0 and NCNN to 20261020. All six models now use the same PNNX conversion process for FP16 weights.
- The demos show newly enrolled faces first. The Linux demo can restart the camera preview after a stall.
