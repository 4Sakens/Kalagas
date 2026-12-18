# Android features on the web

Made from `kalagas/data/android_apis.json`. `kalagas report APP` lists the ones an app uses.

| Feature | On the web |
| --- | --- |
| In-app purchases | Google Play Billing does not exist on the web. If you own the app, sell through a web payment provider such as Stripe and check purchases on your own server. Never unlock paid items just because the billing call fails |
| Licence or integrity checks | These protect the app. Kalagas does not remove them; build from your own source or ask the owner |
| Ads | Mobile ad SDKs do not run in a browser. Use a web ad product, or leave ads out of your port |
| Play Games, sign-in | Use a web sign-in library and your own leaderboard service, or keep scores on the device |
| Firebase | Firebase has a web SDK with the same services; add a web app to the project |
| Sound playback | Web Audio, or howler.js for a simple interface. Sound can only start after the first touch |
| Touch, keys and controllers | Pointer, keyboard and Gamepad events. The Kalagas runtime can map keys to touches |
| Saved settings and files | localStorage for settings, IndexedDB for files (localForage helps), sql.js for SQLite. Native ports write to /save |
| Networking | fetch. The server must allow your site through CORS |
| Raw sockets and multiplayer | WebSocket or WebRTC. The server side has to change too |
| Motion sensors | DeviceMotion and DeviceOrientation events. iPads ask for permission after a tap. Offer touch controls as well |
| Vibration | navigator.vibrate where it exists. iPhone and iPad browsers do not have it |
| Camera and microphone | getUserMedia, over https, with the player's permission |
| Location | navigator.geolocation, over https, with permission |
| Notifications and background work | Web Push for installed web apps. A page cannot keep working in the background |
| Web views | An iframe, or a link. Pages that forbid framing will not show |
| Bluetooth, NFC and USB | Web Bluetooth and WebUSB exist only in some browsers, and not on iPad |
| Protected media | Needs the rights holder's own web player |
| Code loaded at run time | Part of the code may not be inside this package |

## Permissions

| Permission | On the web |
| --- | --- |
| `INTERNET` | nothing needed |
| `ACCESS_NETWORK_STATE` | navigator.onLine |
| `VIBRATE` | navigator.vibrate; not on iPad |
| `WAKE_LOCK` | Screen Wake Lock API |
| `CAMERA` | getUserMedia |
| `RECORD_AUDIO` | getUserMedia |
| `ACCESS_FINE_LOCATION` | navigator.geolocation |
| `ACCESS_COARSE_LOCATION` | navigator.geolocation |
| `READ_EXTERNAL_STORAGE` | a file picker |
| `WRITE_EXTERNAL_STORAGE` | a download |
| `READ_MEDIA_IMAGES` | a file picker |
| `POST_NOTIFICATIONS` | Web Push |
| `BILLING` | a web payment provider |
| `AD_ID` | leave it out |
| `FOREGROUND_SERVICE` | not possible in a page |
| `RECEIVE_BOOT_COMPLETED` | not possible in a page |
| `BLUETOOTH_CONNECT` | Web Bluetooth in some browsers |
| `READ_CONTACTS` | Contact Picker in some browsers |
| `CHECK_LICENSE` | not portable: a licence check |
