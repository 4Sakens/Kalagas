plugins {
    java
    war
    id("org.teavm") version "0.17.1"
}
repositories { mavenCentral() }
dependencies { teavm(teavm.libs.jsoApis) }
teavm.js {
    addedToWebApp = true
    mainClass = "kalagas.Main"
}
