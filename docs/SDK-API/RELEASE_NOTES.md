# HiFace 0.8.50

- All five SDKs support an optional extra field for an employee ID, nickname or JSON string of up to 1,024 UTF-8 bytes. Omit extra to keep its current value or pass an empty string to clear it. Matching ignores this field.
- After a successful camera search, the next search starts after a configurable interval of 200–5,000 ms. The default is 200 ms. Face detection continues during the interval, and the Demo shows “Search successful” without a countdown.
- The Demo lets you select a default camera and adjust zoom. Available zoom levels depend on the device and capture mode.
- Commercial licenses support SDK upgrades within the same major version, starting with the version for which the license was issued. Upgrading preserves the original scope and expiry.
- Camera search supports optional RGB liveness without a separate face capture grant. Camera verification checks the RGB liveness grant whenever an action is requested.
