# The app's own Java, which bridge.c and the manifest know by name.
-keep class com.music.bitchord.blood.** { *; }
-dontobfuscate
# Discord's SDK, in builds that have it. Its library calls these by name.
-keep class com.discord.** { *; }
-dontwarn com.discord.**
# What it signs people in with, and that isn't used.
-dontwarn androidx.browser.**
# Only for apps with fragments, which this isn't.
-dontwarn androidx.fragment.app.**
# Annotations.
-dontwarn kotlin.**
