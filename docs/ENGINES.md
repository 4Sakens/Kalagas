# Engines

Made from `kalagas/data/engines.json`. To support another engine, add an entry there.

| Engine | Web port | What to expect |
| --- | --- | --- |
| Unity (IL2CPP) | hard | Assets and scenes come back well. Game code comes back as signatures, so logic must be rewritten or recovered method by method |
| Unity (Mono) | a real project | The best Unity case: real C# decompiles from the DLLs, so a full web rebuild is realistic |
| Unreal Engine | very hard | No practical direct route. Use extracted assets in a new web engine project |
| Godot | moderate | Full project recovery is common for GDScript games, then Godot exports to web directly |
| GameMaker | hard | Code and sprites extract well, but you must reassemble a GameMaker project to use its HTML5 export |
| Cocos Creator / Cocos2d-JS | moderate | The game logic is JavaScript. It needs the web engine runtime in place of the native one |
| Cocos2d-x (C++ or Lua) | hard | Lua games can move to another Lua runtime. C++ games need decompiling first |
| libGDX | a real project | Good route: decompiled Java plus gdx-teavm gives a real browser build once the code compiles again |
| Defold | hard | Defold has a web target, but you need the project source to use it |
| Flutter | very hard | With source, flutter build web. Without it, rebuild the screens by hand |
| React Native | a real project | The JavaScript is recoverable. Map components to react-native-web and replace native modules |
| RPG Maker MV/MZ | easy | Usually runs with small fixes, because the game is already a web page |
| Construct | easy | Usually runs with small fixes, because the game is already a web page |
| Capacitor / Cordova | easy | Usually runs with small fixes, because the game is already a web page |
| Adobe AIR / Flash | moderate | Ruffle can run many of these SWFs directly; ActionScript 3 coverage varies by game |
| LÖVE | easy | Strong route: the Lua source is in the package and love.js runs it |
| Ren'Py | moderate | Ren'Py has its own web target once the project is unpacked |
| Solar2D / Corona | hard | Solar2D has an HTML5 target, but it needs readable Lua source |
| Xamarin / .NET MAUI | hard | C# logic is recoverable and can move to Blazor; screens need rebuilding |
| Native C/C++ game | hard | If one 64-bit ARM library holds the game, the experimental recompiler may run it as it is. Otherwise the code has to be rebuilt by hand. Check first for public source |
| Java / Kotlin app | hard | Logic can go through TeaVM. Screens built with android.* must be rewritten for the browser |

## Unity (IL2CPP)

Text: kalagas unity text APP -o text, then look for strings in global-metadata.dat through Cpp2IL

In the way of a web port:

- Method bodies are compiled away
- Native Android plugins need web replacements

## Unity (Mono)

Text: kalagas unity text APP -o text; strings in code live in Assembly-CSharp.dll

In the way of a web port:

- System.Threading and raw sockets do not work in web builds

## Unreal Engine

Text: Localization lives in .locres files inside the .pak

In the way of a web port:

- Unreal dropped its HTML5 target in 4.24
- No source without matching decompilation

## Godot

Text: GDRE can patch translations: --patch-translations=file.csv=res://path.csv

In the way of a web port:

- Godot 4 C# projects cannot export to web (stable docs, December 2026); use Godot 3 or GDScript
- Only the Compatibility renderer works on web

## GameMaker

Text: UndertaleModTool script ExportAllStringsJSON.csx and its importer

In the way of a web port:

- YYC builds contain native code instead of readable GML

## Cocos Creator / Cocos2d-JS

Text: Text is in JSON and JS files under assets/

In the way of a web port:

- .jsc scripts are encrypted or compiled; you need the developer's key or source

## Cocos2d-x (C++ or Lua)

Text: Look in assets/ for .plist, .json, .csv and .lua files

In the way of a web port:

- Game code is native

## libGDX

Text: kalagas strings export for Android text, plus .properties files in assets/

In the way of a web port:

- Obfuscated names make cleanup slower
- Reflection and threads need care in TeaVM

## Defold

Text: Strings are in Lua and GUI files inside game.arcd

In the way of a web port:

- No well-kept full project recovery tool

## Flutter

Text: Look for .arb or .json files in assets/flutter_assets

In the way of a web port:

- Dart is compiled to native code

## React Native

Text: Text is in the JS bundle and any i18n JSON in assets/

In the way of a web port:

- Hermes bytecode decompiles to rough code
- Native modules need web versions

## RPG Maker MV/MZ

Text: RPG Maker text is in www/data/*.json

## Construct

Text: Text is in the HTML, JS and JSON under assets/

## Capacitor / Cordova

Text: Text is in the HTML, JS and JSON under assets/

## Adobe AIR / Flash

Text: JPEXS can export and import text

In the way of a web port:

- AIR-only APIs and native extensions have no browser equivalent

## LÖVE

Text: Strings are in the Lua files

In the way of a web port:

- FFI and custom native modules do not work

## Ren'Py

Text: Use Ren'Py's own translation generator on the unpacked project

## Solar2D / Corona

Text: Strings are in compiled Lua inside resource.car

In the way of a web port:

- Scripts ship as compiled Lua bytecode

## Xamarin / .NET MAUI

Text: Strings are in .resx resources inside the assemblies

In the way of a web port:

- Android UI bindings do not exist on web

## Native C/C++ game

Text: Look for string tables in assets/; text inside .so files has fixed space

In the way of a web port:

- Threads, C++ exceptions and OpenSL ES sound do not work in lifted code yet
- Games split over several libraries need more work

## Java / Kotlin app

Text: kalagas strings export work/apktool -o strings.json --lang es

In the way of a web port:

- No browser runtime provides the android.* classes
