pluginManagement {
    repositories {
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositories {
        mavenCentral()
        maven("https://teavm.org/maven/repository/")
    }
}
rootProject.name = "kalagas-port"
include("core")
