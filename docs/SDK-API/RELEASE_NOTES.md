# HiFace 0.8.52

- All five platforms now support separate RGB liveness thresholds for standalone liveness and 1:1 verification. Both use the same default of 0.90 and inclusive range of 0.80–0.99 as 1:N search. The 1:1 threshold applies only when passive liveness is enabled. Rebuild your app with the updated configuration types.
- With passive liveness and no actions, 1:1 verification starts the default three-second capture window once face size, landmarks and pose qualify. Pitch, yaw and roll must each be within ±25°. With a steady frontal pose, the first sample is taken at 400 ms and the seventh at about 1.55 seconds. Timing for action-based flows is unchanged.
