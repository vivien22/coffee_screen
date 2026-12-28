// Redraws the detailed diagrams of architecture_fr.html, between its two DETAIL marks. The rest of the page is written by hand.
//     npm install elkjs   (in any folder, given by NODE_PATH: <folder>/node_modules)
//     node docs/architecture_build.js
// A block or a link of the code that changes is changed in the lists below, then the page is built again. elkjs places the blocks.
//
// A block:  id: [style, name, what it does]   style: ui ctl con sto hw br app mat (hardware or program outside), "+ref" = detailed in
//           another diagram: the one that has a block of the same name, or the one named in place of what it does.
// A group:  [style, title, [ids]]
// A link:   [from, to, label]   the arrow goes from the one who gives or asks to the one who receives; "<>" as 4th = both ways
const fs = require("fs"), path = require("path");
const ELK = require("elkjs/lib/elk.bundled.js");

const PANELS = [
{ id: "control", title: "La passe et MachineControl",
  text: "CoffeeMachine appelle les étapes dans l’ordre. Les règles des sécurités sont dans SafetyRules (toutes les sécurités : planche « Les sécurités »). MachineControl possède tous les modules et relie ceux qui ne se connaissent pas. Ordre d’une passe : console, gestes, pression, extraction, dimmer, réponses de la console, flash, chaudière, snapshot, écran.",
  nodes: {
    ino: ["app", "coffee_screen.ino", "setup, loop, watchdog"],
    app: ["app", "CoffeeMachine", "ordre de la passe"],
    ui: ["ui+ref", "UserInterface"], con: ["con+ref", "ConsoleCommands"],
    mc: ["ctl", "MachineControl", "décisions, sécurités, réglages en vigueur, snapshot"],
    saf: ["ctl", "SafetyRules", "règles des sécurités"],
    mod: ["ctl+ref", "MachineModes"], hea: ["ctl+ref", "HeaterController"], ext: ["ctl+ref", "ExtractionController"], cal: ["ctl+ref", "PressureCalibration"],
    cup: ["ctl+ref", "CupCounter"], lea: ["ctl+ref", "ShotLearning"], jou: ["ctl+ref", "ExtractionJournal"], sto: ["sto+ref", "Mémoire", "storage"],
    tem: ["hw+ref", "TemperatureSensor"], pre: ["hw+ref", "PressureSensor"], flo: ["hw+ref", "FlowSensor"], dim: ["hw+ref", "PumpDimmer"], wat: ["hw+ref", "WaterLevel"] },
  groups: [],
  links: [["mc", "saf", "mesures, états ; verdict", "<>"], ["ino", "app", "begin, update"], ["app", "mc", "étapes, poids, batterie"], ["app", "ui", "étapes de l’interface"], ["app", "con", "lignes reçues"], ["con", "app", "ConsoleHost"],
    ["ui", "mc", "MachineRequests"], ["mc", "ui", "MachineSnapshot"], ["con", "mc", "ConsoleRequests"], ["mc", "con", "snapshot, réglages, appris"],
    ["tem", "mc", "°C"], ["pre", "mc", "bar, bar/s"], ["flo", "mc", "ml In, Out ; bar", "<>"], ["wat", "mc", "eau %"], ["dim", "mc", "niveau % ; muet", "<>"],
    ["mc", "mod", "activité, vapeur, réglages ; consigne", "<>"], ["mc", "hea", "consigne, °C, débit"], ["mc", "ext", "départ, bar ; état, niveau", "<>"], ["mc", "cal", "bar, ml, g ; niveau, vanne", "<>"],
    ["mc", "cup", "poids, perte", "<>"], ["mc", "lea", "profil, pesée ; appris", "<>"], ["mc", "jou", "échantillons, ligne ; courbe", "<>"], ["mc", "sto", "réglages, OPV", "<>"]] },

{ id: "water", title: "L’eau et la chauffe",
  text: "Ces modules reçoivent aussi leurs ordres et leurs mesures de MachineControl : ces liens sont dans la planche 1.",
  nodes: {
    ext: ["ctl", "ExtractionController", "séquence des phases"],
    seq: ["ctl", "Aides du séquenceur", "NoFlowWatch, PhaseSetpoint, OnDemandWater,", "PuckResistance, WaterEnd, PhaseProgress,", "ExtractionOutcome"],
    pum: ["ctl", "PumpController", "pompe, vanne, verrou"], reg: ["ctl", "Régulation de la pompe", "PressureControl, FlowLimit, HoldMeasure"],
    cal: ["ctl", "PressureCalibration", "étapes de la commande c"],
    mod: ["ctl", "MachineModes", "vapeur, veille"], coo: ["ctl", "BoilerCooldown", "refroidissement"],
    hea: ["ctl", "HeaterController", "relais, puissance"], boi: ["ctl", "BoilerControl", "régulateur LQG, BoilerModel"],
    cup: ["ctl+ref", "CupCounter"], lea: ["ctl+ref", "ShotLearning"], tem: ["hw+ref", "TemperatureSensor"], flo: ["hw+ref", "FlowSensor"], out: ["hw+ref", "DigitalOutput ×3"] },
  groups: [["ctl", "core/control, core/boiler, core/pump", ["mod", "coo", "hea", "boi", "ext", "seq", "pum", "reg", "cal"]]],
  links: [["mod", "coo", "eau, température ; pompe", "<>"], ["mod", "ext", "pompe du refroidissement"], ["ext", "mod", "état, débit"], ["cal", "mod", "calibration en cours"], ["flo", "mod", "ml In"], ["tem", "mod", "°C"],
    ["hea", "boi", "mesures ; puissance", "<>"], ["hea", "out", "relais de chauffe"], ["ext", "seq", "", "<>"], ["ext", "pum", "consigne, mesures ; niveau", "<>"], ["pum", "reg", "mesures ; niveau", "<>"], ["pum", "out", "SSR, vanne"],
    ["ext", "cup", "départ, bar ; volume, débit", "<>"], ["ext", "lea", "résultat calibrable"], ["flo", "ext", "ml In"]] },

{ id: "volume", title: "Le volume et l’apprentissage",
  text: "CupCounter choisit au départ sa source, les débitmètres ou la balance. Si la balance se tait, il revient aux débitmètres.",
  nodes: { ext: ["ctl+ref", "ExtractionController"], mc: ["ctl+ref", "MachineControl"],
    cup: ["ctl", "CupCounter", "choisit la source"], fv: ["ctl", "FlowVolume", "In − Out − perte"], sv: ["ctl", "ScaleVolume", "poids de la tasse"],
    sca: ["ctl", "Scale", "derniers poids reçus"], fd: ["ctl", "FirstDrop", "première goutte"], sd: ["ctl", "StopDelay", "un par source"],
    lea: ["ctl", "ShotLearning", "valeurs apprises"], los: ["ctl", "LossCalibration", "corrige la perte"],
    set: ["sto+ref", "SettingsStore"], sch: ["sto+ref", "StorageScheduler"], flo: ["hw+ref", "FlowSensor"] },
  groups: [["ctl", "core/volume", ["cup", "fv", "sv", "sca", "fd", "sd", "los"]]],
  links: [["ext", "cup", "départ, passe, bar"], ["cup", "ext", "volume, débit, anticipation"], ["mc", "cup", "poids, perte, gains, tare"], ["cup", "mc", "poids, état de la balance"],
    ["cup", "fv", "source, pression"], ["cup", "sv", "source"], ["cup", "sca", "poids"], ["sca", "sv", "g, g/s"], ["fv", "sv", "eau, volume de secours"], ["sv", "fv", "départ, arrêt"],
    ["fv", "fd", "poids, correction", "<>"], ["fv", "sd", "délai", "<>"], ["sv", "sd", "délai", "<>"], ["flo", "fv", "ml et ml/min, In et Out"],
    ["mc", "lea", "profil, pesée, CAL"], ["lea", "mc", "LearnedValues"], ["ext", "lea", "résultat calibrable"], ["lea", "cup", "délais, barloss, goutte", "<>"],
    ["lea", "los", "barloss", "<>"], ["mc", "los", "perte", "<>"], ["lea", "set", "lit, écrit", "<>"], ["sch", "lea", "writeNext"]] },

{ id: "storage", title: "Le journal et la mémoire flash",
  text: "StorageScheduler fait au plus une écriture par passe, au calme. Les écritures qui ne peuvent pas attendre partent directement de MachineControl ou de ShotLearning.",
  nodes: { mc: ["ctl+ref", "MachineControl"], lea: ["ctl+ref", "ShotLearning"], app: ["app+ref", "CoffeeMachine"],
    jou: ["ctl", "ExtractionJournal", "ligne et courbe"], rec: ["ctl", "FlowRecorder", "courbe en mémoire vive"], liv: ["ctl", "LiveSamples", "un échantillon / 100 ms"],
    jl: ["ctl", "JournalLines", "compose la ligne"], pas: ["ctl", "PastCoffees", "cafés revus à l’écran"],
    sch: ["sto", "StorageScheduler", "ordre des écritures"], set: ["sto", "SettingsStore", "réglages, appris, OPV"], jst: ["sto", "Journal", "lignes et courbes"],
    boo: ["sto", "BootLog", "causes des démarrages"], txt: ["sto", "JournalText", "texte du journal"], fmt: ["sto", "JournalFormat", "format d’une ligne"],
    fla: ["sto", "Flash", "adresses : FlashMap"], sc: ["con+ref", "SerialConsole"], cc: ["con+ref", "ConsoleCommands"],
    co: ["hw+ref", "ConsoleOut"], evt: ["con+ref", "ConsoleEvents"], chip: ["mat", "Mémoire flash", "de données, du R4"] },
  groups: [["ctl", "core/control", ["jou", "rec", "liv", "jl", "pas"]], ["sto", "core/storage", ["sch", "set", "jst", "boo", "txt", "fmt", "fla"]]],
  links: [["mc", "jou", "échantillons, ligne, CAL"], ["jou", "mc", "courbe, état"], ["mc", "jl", "valeurs, ligne", "<>"], ["jou", "rec", "échantillons, courbe", "<>"], ["jou", "liv", "échantillons"],
    ["liv", "evt", "échantillons"], ["jou", "evt", "fin des échantillons"], ["jou", "jst", "ligne, courbe"], ["jst", "pas", "anciens cafés"], ["mc", "pas", "tours, repos"], ["pas", "mc", "PastCoffee"],
    ["mc", "sch", "à écrire, moment calme"], ["sch", "jou", "write, stepCurve"], ["sch", "lea", "writeNext"], ["sch", "set", "réglages, OPV"], ["sch", "boo", "écrire"], ["sch", "evt", "journal changé"], ["sch", "co", "CAL OPV stored"],
    ["mc", "set", "charge, zéro, OPV, réglages", "<>"], ["lea", "set", "valeurs apprises", "<>"], ["app", "boo", "cause du démarrage"], ["cc", "boo", "demande p"], ["boo", "co", "lignes"],
    ["set", "fla", "blocs", "<>"], ["jst", "fla", "blocs", "<>"], ["boo", "fla", "octets", "<>"], ["fla", "chip", "seul accès", "<>"],
    ["jst", "txt", "lignes, courbes"], ["txt", "fmt", "ligne, texte", "<>"], ["txt", "sc", "morceaux de texte"]] },

{ id: "ui", title: "L’interface",
  text: "Les réglages modifiés ici sont un brouillon, transmis au contrôle quand il est validé. L’écran ne connaît la machine que par le snapshot.",
  nodes: { app: ["app+ref", "CoffeeMachine"], mc: ["ctl+ref", "MachineControl"],
    ui: ["ui", "UserInterface", "sens de chaque geste"], inp: ["ui", "UserInput", "gestes, mode réglage"], ed: ["ui", "ParameterEditor", "brouillon des réglages"],
    pan: ["ui", "ParameterPanel", "sélection, modes"], fee: ["ui", "ScreenFeed", "snapshot vers l’écran"],
    scr: ["ui", "ScreenController", "état de l’écran"], pro: ["ui", "ProfileScreen", "choix du profil"], gra: ["ui", "PressureGraph", "courbe de pression"], rin: ["ui", "ProgressRing", "arc, jauge"],
    ani: ["ui", "DigitRoll, Blinker", "chiffres, clignotements"], bac: ["ui", "BacklightFade", "fondus"], dis: ["ui", "Display", "DisplayText, DisplayArc,", "DisplayGraph, DisplayIcons"], drv: ["ui", "Screen", "sorties SPI rapides"],
    enc: ["hw+ref", "CJMCU111"], but: ["hw+ref", "PushButton ×2"], ste: ["hw+ref", "SteamSwitch"], lcd: ["mat", "Écran rond", "GC9A01"] },
  groups: [["ui", "user/ui", ["ui", "inp", "ed", "pan", "fee"]], ["ui", "user/display", ["scr", "pro", "gra", "rin", "ani", "bac", "dis", "drv"]]],
  links: [["app", "ui", "étapes, gestes de la console"], ["ui", "app", "état de l’interface"], ["ui", "mc", "MachineRequests"], ["mc", "ui", "MachineSnapshot"],
    ["enc", "inp", "crans, appuis"], ["but", "inp", "départ, sélection"], ["ste", "inp", "vapeur"], ["inp", "ui", "UserEvent"], ["ui", "inp", "état, mode réglage"],
    ["ui", "ed", "édition", "<>"], ["ui", "pan", "sélection, modes"], ["pan", "ed", "modifie, lit", "<>"], ["pan", "scr", "ce qui a changé"],
    ["ui", "fee", "snapshot"], ["ed", "fee", "brouillon"], ["inp", "fee", "mode réglage"], ["fee", "scr", "valeurs, courbe, alertes"], ["ui", "scr", "dessin, pages"], ["scr", "ui", "page, animation"],
    ["ed", "scr", "DraftView"], ["ed", "pro", "DraftView"], ["scr", "pro", ""], ["scr", "gra", "courbe"], ["scr", "rin", "progression"], ["scr", "ani", "", "<>"], ["scr", "bac", ""],
    ["scr", "dis", "textes, icônes"], ["pro", "dis", "dessine"], ["gra", "dis", "dessine"], ["rin", "dis", "dessine"], ["bac", "dis", "luminosité"], ["dis", "drv", "pixels"], ["drv", "lcd", "SPI"], ["dis", "lcd", "rétroéclairage"]] },

{ id: "console", title: "La console",
  text: "La ligne USB est la seule entrée distante. Poids et batterie passent par CoffeeMachine, qui les donne au contrôle. Ce que le contrôle annonce de lui-même (tare, échantillons, journal changé) passe par l’interface MachineEvents, dont ConsoleEvents fait des lignes.",
  nodes: { host: ["mat", "Pont, téléphone ou PC", "un seul à la fois, en USB"], sc: ["con", "SerialConsole", "lit les lettres et les lignes"], cc: ["con", "ConsoleCommands", "répond : s c o g b p e h d l"],
    rs: ["con", "RemoteSettings", "noms et bornes des réglages"], evt: ["con", "ConsoleEvents", "TARE, S, S END, S DROP, NEWSHOT"], app: ["app+ref", "CoffeeMachine"], ui: ["ui+ref", "UserInterface"], mc: ["ctl+ref", "MachineControl"],
    txt: ["sto+ref", "JournalText"], boo: ["sto+ref", "BootLog"], co: ["hw", "ConsoleOut", "toutes les sorties texte"],
    fla: ["sto+ref", "Flash"], per: ["hw", "Perf", "durées des tâches"], mem: ["hw", "MemoryUse", "pile et tas"], enc: ["hw+ref", "CJMCU111"], liv: ["ctl+ref", "LiveSamples"], jou: ["ctl+ref", "ExtractionJournal"], sch: ["sto+ref", "StorageScheduler"] },
  groups: [["con", "console", ["sc", "cc", "rs", "evt"]], ["hw", "hw/platform", ["co", "per", "mem"]]],
  links: [["host", "sc", "commandes, w poids, a batterie"], ["co", "host", "texte USB"], ["sc", "app", "lignes, poids, batterie"], ["app", "cc", "ligne à traiter"], ["sc", "cc", "demandes b p e h d l"],
    ["cc", "rs", "lit, change", "<>"], ["cc", "app", "ConsoleHost : réglages, gestes"], ["app", "ui", "geste, réglages remplacés"], ["ui", "app", "état, brouillon validé"],
    ["app", "mc", "poids, batterie, réglages"], ["cc", "mc", "ConsoleRequests"], ["mc", "cc", "snapshot, réglages, appris"], ["enc", "cc", "diagnostic (e)"], ["cc", "boo", "demande p"], ["boo", "co", "démarrages"], ["fla", "per", "durée des écritures"],
    ["txt", "sc", "journal (j)"], ["per", "sc", "durées (p)"], ["mem", "sc", "mémoire (p)"], ["app", "per", "temps mesurés"],
    ["sc", "co", "journal, version, mesures"], ["cc", "co", "réponses"], ["rs", "co", "liste des réglages"], ["mc", "evt", "tare"], ["liv", "evt", "échantillons"], ["jou", "evt", "fin des échantillons"], ["sch", "evt", "journal changé"], ["evt", "co", "lignes"],
    ["mc", "co", "HELD FLOW, calibration"], ["sch", "co", "CAL OPV stored"]] },

{ id: "hardware", title: "Les pilotes et le matériel",
  text: "Interruptions, convertisseur analogique et bus I2C dépendent de la carte : ils sont dans hw/platform, à réécrire pour l’ESP32.",
  nodes: { inp: ["ui+ref", "UserInput"], mc: ["ctl+ref", "MachineControl"], fv: ["ctl+ref", "FlowVolume"], act: ["ctl+ref", "PumpController"], hea: ["ctl+ref", "HeaterController"],
    enc: ["hw", "CJMCU111", "encodeur"], but: ["hw", "PushButton ×2", "départ, sélection"], ste: ["hw", "SteamSwitch", "antirebond"], flo: ["hw", "FlowSensor", "FlowInCorrection"], pre: ["hw", "PressureSensor", "PressureFilter (Kalman)"],
    tem: ["hw", "TemperatureSensor", "MAX31865"], dim: ["hw", "PumpDimmer", "niveau de la pompe"], wat: ["hw", "WaterLevel", "niveau du réservoir"], out: ["hw", "DigitalOutput ×3", "chauffe, pompe, vanne"],
    pin: ["hw", "PinInterrupts", "impulsions, encodeur"], adc: ["hw", "PressureAdc", "timer et convertisseur"], i2c: ["hw", "I2cBus", "bus partagé"],
    henc: ["mat", "Encodeur", "rotation et appui"], hbut: ["mat", "Boutons", ""], hste: ["mat", "Interrupteur vapeur", ""], hflo: ["mat", "Débitmètres", "In (pompe), Out (OPV)"], hpre: ["mat", "Transducteur", "0 à 12 bar"],
    htem: ["mat", "Sonde PT100", "MAX31865"], hdim: ["mat", "Dimmer", "adresse 0x50"], hwat: ["mat", "Capteur à ultrasons", "adresse 0x57"], hout: ["mat", "Relais et SSR", "chauffe, pompe, vanne"] },
  groups: [["hw", "hw/drivers", ["enc", "but", "ste", "flo", "pre", "tem", "dim", "wat", "out"]], ["hw", "hw/platform", ["pin", "adc", "i2c"]]],
  links: [["henc", "pin", "GA, GB"], ["pin", "enc", "crans"], ["henc", "enc", "appui"], ["enc", "inp", "crans, appuis"], ["hbut", "but", "broche"], ["but", "inp", "appuis"], ["hste", "ste", "broche"], ["ste", "inp", "ouvert, fermé"],
    ["hflo", "pin", "impulsions"], ["pin", "flo", "impulsions datées"], ["flo", "fv", "ml In, Out"], ["flo", "mc", "ml In, Out"], ["mc", "flo", "bar"], ["hpre", "adc", "0,5 à 4,5 V"], ["adc", "pre", "moyennes"], ["pre", "mc", "bar"],
    ["htem", "tem", "SPI", "<>"], ["tem", "mc", "°C"], ["mc", "dim", "niveau %", "<>"], ["dim", "i2c", "", "<>"], ["wat", "mc", "eau %"], ["wat", "i2c", "", "<>"], ["i2c", "hdim", "I2C", "<>"], ["i2c", "hwat", "I2C", "<>"],
    ["act", "out", "SSR, vanne"], ["hea", "out", "chauffe"], ["out", "hout", "broches"]] },

{ id: "safety", title: "Les sécurités",
  text: "Les règles que MachineControl applique sont dans SafetyRules, dont l’en-tête liste toutes les sécurités. Les autres gardent un état ou un délai : elles restent dans leur module. Aucune ne remplace un fusible thermique indépendant.",
  nodes: {
    pre: ["hw+ref", "PressureSensor"], wat: ["hw+ref", "WaterLevel"], dim: ["hw+ref", "PumpDimmer"], flo: ["hw+ref", "FlowSensor"], tem: ["hw+ref", "TemperatureSensor"],
    over: ["ctl", "Surpression", "12 bar, ou hors échelle pompe en marche"], bas: ["ctl", "Panier aveugle", "utilitaire sans pression fiable, rinçage contre le panier"],
    tan: ["ctl", "Réservoir vide", "rien ne démarre"], mut: ["ctl", "Dimmer muet", "pompe en marche"],
    mc: ["ctl+ref", "MachineControl"], ext: ["ctl+ref", "ExtractionController"], nof: ["ctl", "Pas d’eau", "NoFlowWatch, 2 ml en 5 s"], lon: ["ctl", "Extraction trop longue", "DURATION_MAX, panier oublié"],
    loc: ["ctl", "Verrou de la pompe", "PumpController, jusqu’au redémarrage"], cal: ["ctl+ref", "PressureCalibration"], coo: ["ctl+ref", "BoilerCooldown"],
    pro: ["hw", "Défaut de sonde", "une seule lecture, jusqu’au redémarrage"], hea: ["ctl", "Chauffe coupée", "HeaterController : sonde, dépassement"], mod: ["ctl", "Machine oubliée", "MachineModes : veille, fin de la vapeur"],
    pum: ["ctl+ref", "PumpController"], relay: ["ctl+ref", "HeaterController"], dog: ["hw", "Chien de garde", "boucle figée 5,6 s"], rst: ["app", "Redémarrage", "sorties coupées d’abord"] },
  groups: [["ctl", "core/control/SafetyRules.h", ["over", "bas", "tan", "mut"]]],
  links: [["pre", "over", "5 fenêtres de suite"], ["pre", "bas", "bar, bar/s, fiable"], ["wat", "tan", "0 %"], ["dim", "mut", "silence"],
    ["over", "mc", "tout arrêter"], ["bas", "mc", "arrêter, refuser"], ["tan", "mc", "refuser le départ"], ["mut", "mc", "arrêter"], ["mc", "loc", "surpression"], ["mc", "ext", "arrêt"], ["loc", "pum", "pompe bloquée"],
    ["flo", "nof", "ml In"], ["nof", "ext", "pause ou erreur"], ["lon", "ext", "erreur"], ["ext", "pum", "arrêt"], ["cal", "mc", "11,5 bar, sans eau, capteur"], ["coo", "ext", "sans eau, sans sonde, limites"],
    ["tem", "pro", "défaut, valeur absurde"], ["pro", "hea", "ERR"], ["mod", "hea", "ne pas chauffer"], ["hea", "relay", "relais ouvert"], ["dog", "rst", ""]] },

{ id: "bridge", title: "Le pont ESP32",
  text: "La réception USB, la balance, les poids, la mise à jour du R4 et la surveillance ont leur tâche. Le serveur web et le reste tournent dans loop().",
  nodes: { r4: ["mat", "Nano R4", "USB"], sca: ["mat", "Balance", "Timemore Dot"], ntp: ["mat", "Serveur NTP", "heure"], nav: ["br+ref", "Navigateur, app", "clients"],
    usb: ["br", "UsbCdcHost", "hôte USB, CdcDescriptor"], rx: ["br", "onR4Data", "SampleSplit, tâche USB"], wr: ["br", "writeToR4", "un écrivain à la fois"],
    dot: ["br", "TimemoreDot", "TimemoreDotProtocol"], st: ["br", "scaleTask", "connexion, tare"], wt: ["br", "weightTask", "poids, batterie"],
    ut: ["br", "updateTask", "DfuProtocol"], ring: ["br", "Texte du R4", "console, réponse, version"], fc: ["br", "FastCurve", "échantillons 100 ms"],
    jr: ["br", "Copie du journal", "JournalReads"], web: ["br", "PieceWebServer", "HostName, ActionRequest,", "CommandKind, ListAnswer"], fs: ["br", "LittleFS", "FastFiles, journal, image R4, APK"],
    log: ["br", "EventLog", "événements"], lw: ["br", "loopWatchTask", "LoopWatch"], wifi: ["br", "keepWifi", "réseau, point d’accès"], ota: ["br", "ArduinoOTA", "mise à jour du pont"], pc: ["mat", "PC de développement", "tools/check.sh"], page: ["br", "page.h", "journal_viewer.html"] },
  groups: [["br", "bridge/, XIAO ESP32-S3 Plus", ["usb", "rx", "wr", "dot", "st", "wt", "ut", "ring", "fc", "jr", "web", "fs", "log", "lw", "wifi", "ota", "page"]]],
  links: [["r4", "usb", "CDC, DFU", "<>"], ["usb", "rx", "octets reçus"], ["wr", "usb", "lignes"], ["rx", "fc", "lignes S"], ["rx", "ring", "texte"], ["rx", "st", "TARE"], ["rx", "jr", "NEWSHOT"],
    ["sca", "dot", "Bluetooth", "<>"], ["st", "dot", "connexion, tare"], ["dot", "wt", "poids, batterie"], ["wt", "wr", "w, a"], ["ut", "usb", "bootloader, DFU"], ["ut", "wr", "v"],
    ["web", "wr", "commandes"], ["ring", "web", "réponses, /console"], ["jr", "wr", "j"], ["ring", "jr", "journal lu"], ["jr", "web", "copie, R4 absent"], ["jr", "fs", "copie", "<>"], ["fc", "fs", "un fichier par café"], ["fs", "web", "/fast, /app.apk"],
    ["web", "fs", "APK, image du R4"], ["web", "ut", "image du R4"], ["web", "st", "tare"], ["dot", "web", "état, poids"], ["log", "web", "/log"], ["page", "web", "/"], ["nav", "web", "HTTP", "<>"],
    ["lw", "log", "boucle figée"], ["dot", "log", "connexions"], ["ntp", "jr", "date de la copie"], ["wifi", "log", "réseau"], ["usb", "log", "connexions"], ["pc", "ota", "firmware du pont"], ["pc", "web", "/update, /app"]] },

{ id: "clients", title: "L’app Android et la page du journal",
  text: "La même page sert à l’app, au navigateur par le pont, et au PC en USB. L’app lit la machine en USB ou par le pont, jamais les deux.",
  nodes: { page: ["br", "journal_viewer.html", "dans l’app"], main: ["br", "MainActivity", "AndroidSerial"], ml: ["br", "MachineLink", "USB"], bl: ["br", "BridgeLink", "HTTP"], hw: ["br", "HomeWifi", "réseau du pont"],
    sl: ["br", "ScaleLink", "Bluetooth"], tp: ["br", "TimemoreProtocol", "trames"], au: ["br", "AppUpdate", "APK du pont"], bp: ["br", "BridgePage", "page /status"], sp: ["mat", "SharedPreferences", "journal, balance, adresse"], ins: ["mat", "Installateur Android", ""],
    r4: ["mat", "Nano R4", "console USB"], pont: ["br+ref", "Pont ESP32", "bridge"], sca: ["mat", "Balance", "Timemore Dot"], nav: ["br", "journal_viewer.html", "navigateur, par le pont"], pc: ["br", "journal_viewer.html", "PC, Web Serial"] },
  groups: [["br", "app/", ["page", "main", "ml", "bl", "hw", "sl", "tp", "au", "bp"]]],
  links: [["page", "main", "read, set, heat, tare"], ["main", "page", "journal, réglages, poids"], ["main", "ml", "j, h, s, poids"], ["ml", "main", "réponses, TARE"], ["ml", "r4", "USB direct", "<>"],
    ["main", "bl", "j, h, s, tare", "<>"], ["bl", "pont", "/command /state /tare /app.apk", "<>"], ["hw", "bl", "réseau Wi-Fi"], ["main", "hw", "démarre, lie"], ["main", "sl", "tare, arrêt"], ["sl", "main", "poids, état"], ["sl", "tp", "trames", "<>"], ["sl", "sca", "Bluetooth direct", "<>"],
    ["main", "au", "mettre à jour"], ["bl", "au", "APK"], ["au", "ins", "APK vérifié"], ["main", "bp", "ouvre"], ["bp", "pont", "/status", "<>"], ["main", "sp", "dernier journal", "<>"], ["sl", "sp", "balance connue", "<>"], ["bl", "sp", "adresse", "<>"],
    ["nav", "pont", "HTTP", "<>"], ["pc", "r4", "USB direct", "<>"], ["pont", "r4", "USB", "<>"], ["pont", "sca", "Bluetooth", "<>"]] },
];

// The number of the diagram a "+ref" block sends to
PANELS.forEach((panel, i) => { panel.title = `${i + 1}. ${panel.title}`; });
for (const panel of PANELS) for (const n of Object.values(panel.nodes)) if (n[0].endsWith("+ref")) {
  const i = PANELS.findIndex((p) => n[2] ? p.id === n[2] : Object.values(p.nodes).some((m) => m[1] === n[1] && !m[0].endsWith("+ref")));
  if (i < 0) throw new Error(`${panel.id}: ${n[1]} is detailed nowhere`);
  n[2] = `planche ${i + 1}`;
}

const esc = (s) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/"/g, "&quot;");
const size = ([, name, ...lines]) => {
  const rows = lines.filter(Boolean);
  return { width: Math.ceil(Math.max(name.length * 8.1, ...rows.map((l) => l.length * 6.7), 70) + 24), height: 32 + rows.length * 16 };
};

async function draw(panel) {
  const ids = Object.keys(panel.nodes);
  for (const [a, b] of panel.links) if (!panel.nodes[a] || !panel.nodes[b]) throw new Error(`${panel.id}: unknown block in ${a} -> ${b}`);
  for (const id of ids) if (!panel.links.some(([a, b]) => a === id || b === id)) throw new Error(`${panel.id}: ${id} has no link`);
  const node = (id) => ({ id, ...size(panel.nodes[id]) });
  const grouped = new Set(panel.groups.flatMap((g) => g[2]));
  const graph = {
    id: "root",
    layoutOptions: {
      "elk.algorithm": "layered", "elk.direction": panel.direction || "DOWN", "elk.edgeRouting": "ORTHOGONAL", "elk.hierarchyHandling": "INCLUDE_CHILDREN",
      "elk.json.edgeCoords": "ROOT", "elk.json.shapeCoords": "ROOT", "elk.padding": "[top=10,left=10,bottom=10,right=10]",
      "elk.spacing.nodeNode": "26", "elk.layered.spacing.nodeNodeBetweenLayers": "34", "elk.spacing.edgeNode": "16", "elk.spacing.edgeEdge": "13",
      "elk.layered.spacing.edgeNodeBetweenLayers": "16", "elk.layered.spacing.edgeEdgeBetweenLayers": "11", "elk.spacing.edgeLabel": "3",
      "elk.layered.nodePlacement.strategy": "NETWORK_SIMPLEX", "elk.layered.thoroughness": "60", "elk.edgeLabels.inline": "false",
    },
    children: [
      ...panel.groups.map(([, , members], i) => ({ id: "g" + i, layoutOptions: { "elk.padding": "[top=42,left=18,bottom=18,right=18]" }, children: members.map(node) })),
      ...ids.filter((id) => !grouped.has(id)).map(node),
    ],
    edges: panel.links.map(([a, b, label], i) => ({
      id: "e" + i, sources: [a], targets: [b], labels: label ? [{ text: label, width: Math.ceil(label.length * 7.5) + 6, height: 16 }] : [],
    })),
  };
  const out = await new ELK().layout(graph);
  let s = "", titles = "";
  const blocks = [];
  for (const c of out.children) {
    if (c.id in panel.nodes) { blocks.push(c); continue; }
    const [style, title] = panel.groups[+c.id.slice(1)];
    s += `<rect class="g ${style}" x="${c.x}" y="${c.y}" width="${c.width}" height="${c.height}" rx="10"/>`;
    titles += `<text class="gt" x="${c.x + 14}" y="${c.y + 24}">${esc(title)}</text>\n`;
    blocks.push(...c.children);
  }
  let labels = "";
  for (const e of out.edges) {
    const [a, b, , both] = panel.links[+e.id.slice(1)];
    const q = e.sections[0];
    const points = [q.startPoint, ...(q.bendPoints || []), q.endPoint].map((p) => `${+p.x.toFixed(1)},${+p.y.toFixed(1)}`).join(" ");
    s += `<polyline class="e" data-a="${a}" data-b="${b}" points="${points}" marker-end="url(#ar-${panel.id})"${both ? ` marker-start="url(#ar-${panel.id})"` : ""}/>\n`;
    for (const l of e.labels || []) labels += `<g data-a="${a}" data-b="${b}"><text class="l" x="${(l.x + l.width / 2).toFixed(1)}" y="${(l.y + 12.5).toFixed(1)}" text-anchor="middle">${esc(l.text)}</text></g>\n`;
  }
  for (const n of blocks) {
    const [style, name, ...lines] = panel.nodes[n.id];
    const x = (n.x + n.width / 2).toFixed(1);
    s += `<g class="b ${style.replace("+", " ")}" data-n="${n.id}" tabindex="0"><rect x="${n.x}" y="${n.y}" width="${n.width}" height="${n.height}" rx="6"/><text class="bt" x="${x}" y="${n.y + 21}">${esc(name)}</text>` +
      lines.filter(Boolean).map((l, i) => `<text class="bs" x="${x}" y="${n.y + 38 + i * 16}">${esc(l)}</text>`).join("") + "</g>\n";
  }
  const w = Math.ceil(out.width), h = Math.ceil(out.height);
  return `<h3>${esc(panel.title)}</h3>\n<p>${esc(panel.text)}</p>\n<div class="scroll"><svg class="detail" style="width:${w}px" viewBox="0 0 ${w} ${h}" role="img" aria-label="${esc(panel.title)}">\n${s}${titles}${labels}` +
    `<defs><marker id="ar-${panel.id}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="8" markerHeight="8" orient="auto-start-reverse"><path class="ah" d="M0 1 10 5 0 9z"/></marker></defs></svg></div>\n`;
}

(async () => {
  const file = path.join(__dirname, "architecture_fr.html");
  const page = fs.readFileSync(file, "utf8");
  const start = "<!-- DETAIL: built by architecture_build.js -->\n", end = "<!-- /DETAIL -->";
  const from = page.indexOf(start), to = page.indexOf(end);
  if (from < 0 || to < 0) throw new Error("the DETAIL marks are not in the page");
  let detail = "";
  for (const panel of PANELS) detail += await draw(panel);
  fs.writeFileSync(file, page.slice(0, from + start.length) + detail + page.slice(to));
  console.log(PANELS.map((p) => `${p.id}: ${Object.keys(p.nodes).length} blocks, ${p.links.length} links`).join("\n"));
})();
