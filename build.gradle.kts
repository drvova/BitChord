buildscript {
    repositories {
        google()
    }
    dependencies {
        // Newer than what AGP 8.10.1 bundles (8.10.9), whose R8 can't read the metadata of Kotlin 2.3 and later.
        classpath("com.android.tools:r8:8.13.23")
    }
}

// The watch app's version. Android refuses an update whose code is lower than the installed one's.
extra["bitchordVersionCode"] = 48
extra["bitchordVersionName"] = "1.12"
// "beta2" and the like, for a build before the release.
extra["bitchordBetaSuffix"] = ""

plugins {
    id("com.android.application") version "8.10.1" apply false
    id("org.jetbrains.kotlin.android") version "2.4.21" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.4.21" apply false
}
