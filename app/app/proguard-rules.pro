# What R8 must not remove nor rename in the app. It only follows the calls of the Java code: whatever is reached by its NAME needs a
# rule here. A new library: look for its own rules (a file proguard.txt in its .aar) and for reflection in its code, then try it on a phone.

# The names stay, so that the traces of a crash can be read as they are; the lines too
-dontobfuscate
-keepattributes SourceFile,LineNumberTable,*Annotation*

# AndroidSerial, which web/journal_viewer.html calls by name
-keepclassmembers class fr.coffee.journal.** {
    @android.webkit.JavascriptInterface <methods>;
}

# usb-serial-for-android: its prober calls getSupportedDevices() (and probe()) and the constructor of each driver by reflection. The
# library brings the same rule in its .aar; written here too, so that a new version without it does not lose the USB in silence
-keep class com.hoho.android.usbserial.driver.* { *; }
