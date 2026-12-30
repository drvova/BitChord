pluginManagement {
    repositories {
        google()
        // Maven Central rate-limits CI runners (HTTP 429), so CI asks Google's mirror of it first.
        if (System.getenv("CI") != null) maven("https://maven-central.storage-download.googleapis.com/maven2/")
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        // See pluginManagement above.
        if (System.getenv("CI") != null) maven("https://maven-central.storage-download.googleapis.com/maven2/")
        mavenCentral()
    }
}

// Gradle is only here for the Wear OS app. The rest is in blood/, which has its own build.
rootProject.name = "BitChord"
include(":wearos")
