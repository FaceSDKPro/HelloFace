# HiFace 0.8.40

- Offline authorization uses a new local database. Existing app data stays in place. Apps using a commercial license must import a valid certificate again after the update.
- The SDK checks app identity, enabled features and gallery limits for commercial licenses. Expiration reminders retry at intervals when storage is busy.
- Liveness and 1:1 verification demos require one face by default. You can enable silent recording and preview the video after a successful check and save. Each successful save removes demo recordings older than 31 days from the dedicated folder.
