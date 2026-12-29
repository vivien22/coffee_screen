# What R8 must not remove nor rename in the app. It only follows the calls of the Java code: whatever is reached by its NAME needs a
# rule here. A new library: look for its own rules (a file proguard.txt in its .aar) and for reflection in its code, then try it on a phone.

# The names stay, so that the traces of a crash can be read as they are; the lines too
-dontobfuscate
-keepattributes SourceFile,LineNumberTable,*Annotation*

# AndroidSerial, which web/journal_viewer.html calls by name
-keepclassmembers class fr.coffee.journal.** {
    @android.webkit.JavascriptInterface <methods>;
}
