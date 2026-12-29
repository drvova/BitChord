# The app's own Java, which bridge.c and the manifest know by name.
-keep class com.music.bitchord.blood.** { *; }
-dontobfuscate
# Only for apps with fragments, which this isn't.
-dontwarn androidx.fragment.app.**
# Annotations.
-dontwarn kotlin.**
