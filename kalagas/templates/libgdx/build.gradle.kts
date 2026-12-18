plugins {
    java
    id("com.github.xpenatan.gdx-teavm") version "1.7.1"
}
dependencies {
    implementation("com.badlogicgames.gdx:gdx:1.14.2")
    implementation(project(":core"))
}
gdxTeaVM {
    assets("assets")
    webDefaults {
        mainClass = "kalagas.WebLauncher"
        htmlTitle = "{{TITLE}}"
    }
    js {}
    wasm {}
}
