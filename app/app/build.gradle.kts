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

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}

// The page of the app is machine/tools/journal_viewer.html of this repository, the same one as on the PC and in the bridge: it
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
    page.set(rootProject.layout.projectDirectory.file("../machine/tools/journal_viewer.html"))
}

androidComponents {
    onVariants { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(copyViewer, CopyViewer::assets)
    }
}

dependencies {
    implementation("com.github.mik3y:usb-serial-for-android:3.12.0")
}
