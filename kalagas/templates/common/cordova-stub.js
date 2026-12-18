// Stand-in for cordova.js / capacitor.js in a browser. Missing native plugins are reported, not faked.
(() => {
  const warned = new Set();
  const missing = (service, action) => {
    const key = `${service}.${action}`;
    if (!warned.has(key)) {
      warned.add(key);
      console.warn(`Kalagas: the game called the native plugin ${key}. Write a web version of it in cordova-stub.js`);
    }
  };
  const handlers = {
    // "Device.getDeviceInfo": (args) => ({ platform: "browser", model: "web", version: "1", uuid: "web" }),
  };
  const exec = (ok, fail, service, action, args) => {
    const handler = handlers[`${service}.${action}`];
    if (!handler) missing(service, action);
    Promise.resolve()
      .then(() => { if (!handler) throw new Error(`no web version of ${service}.${action}`); return handler(args); })
      .then((v) => ok && ok(v), (e) => fail && fail(e.message));
  };
  window.cordova ??= { platformId: "browser", version: "kalagas", plugins: {}, exec, require: (id) => (id === "cordova/exec" ? exec : {}), define() {} };
  window.device ??= { platform: "browser", available: true, model: "web", version: "1", uuid: "web" };
  const ready = () => setTimeout(() => document.dispatchEvent(new Event("deviceready")), 0);
  if (document.readyState === "complete") ready();
  else window.addEventListener("load", ready);
})();
