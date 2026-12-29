plugins {
    id("com.android.application")
}

android {
    namespace = "fr.coffee.journal"
    compileSdk = 37

    defaultConfig {
        applicationId = "fr.coffee.journal"
        minSdk = 29
        targetSdk = 36
        versionCode = 1
        versionName = "1.0"
    }

    // The variant that is shipped is debug (same key as always: it installs over the app on the phone), shrunk by R8 so that it
    // travels fast through the bridge. What only a name reaches (the page, a library by reflection) is kept in proguard-rules.pro
    buildTypes {
        debug {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
        }
    }

    packaging {
        dex.useLegacyPackaging = true   // the code is compressed in the APK
        resources.excludes += listOf("kotlin/**", "META-INF/androidx/**")   // nothing reads them: no Kotlin runs here
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

// The page of the app is web/journal_viewer.html of this repository, the same one as on the PC and in the bridge: it
// is copied into the assets at every build, so there is only one viewer to maintain.
abstract class CopyViewer : DefaultTask() {
    @get:InputFile
    abstract val page: RegularFileProperty

    @get:OutputDirectory
    abstract val assets: DirectoryProperty

    @TaskAction
    fun copy() {
        val target = assets.get().asFile
        target.mkdirs()
        page.get().asFile.copyTo(target.resolve("journal_viewer.html"), overwrite = true)
    }
}

val copyViewer = tasks.register<CopyViewer>("copyViewer") {
    page.set(rootProject.layout.projectDirectory.file("../web/journal_viewer.html"))
}

androidComponents {
    onVariants { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(copyViewer, CopyViewer::assets)
    }
}

dependencies {
    implementation("com.github.mik3y:usb-serial-for-android:3.12.0")
}
