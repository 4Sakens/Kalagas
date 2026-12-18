// The "Java side" of jni_test.cpp
var Module = typeof Module === "undefined" ? {} : Module;
var kept;
Module.java = {
  "com/test/Game.mix(IZFDJLjava/lang/String;B)Ljava/lang/String;": (self, ...a) => a.join("|"),
  "com/test/Game.big": () => -9007199254740991,
  "com/test/Game.flag": () => true,
  "com/test/Game.half": (self, x) => x / 2,
  "com/test/Game.self": (self) => self,
  "com/test/Game.boom": () => { throw new Error("boom"); },
  "com/test/Game.put": (self, o) => { kept = o; },
  "com/test/Game.take": () => kept,
};
