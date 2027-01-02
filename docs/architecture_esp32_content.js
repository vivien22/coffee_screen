// The content of architecture_esp32_fr.html: texts, diagrams, tables, decisions (architecture_esp32_build.js draws them and explains the states).
//
// When a piece of the port is written, its state goes from "new" to "pc"; when it has run ON THE MACHINE, to "run". When a decision is taken, it
// leaves DECISIONS for the table DECIDED, with its date, and its marks {D:...} leave the texts (the build refuses a mark without decision).
// Order of a table row, of a block and of a bar: the state first.

const TITLE = "Architecture logicielle : le portage sur ESP32";

const INTRO = [
  `<p>Aujourd'hui la machine a deux cartes : une <b>Nano R4</b> qui fait le café, et un <b>ESP32</b> qui sert de pont vers le réseau. Le portage met tout sur <b>un seul ESP32</b> : le XIAO du pont. L'ancienne carte du pont, un ESP32-S3 NANO, reprend sans doute ce rôle auprès de la R4 pendant les travaux.</p>`,
  `<p><b>Rien du portage n'a encore tourné sur une carte de la machine.</b> Une bonne partie est écrite et testée au PC. Le reste n'est que dessiné.</p>`,
  `<ul><li>{run} : écrit, et ce code sert aujourd'hui sur la machine, dans la R4 ou dans le pont. Il n'a pas encore tourné sur la nouvelle carte.</li>
<li>{pc} : écrit pour l'ESP32. Compilé, testé au PC quand c'est possible, <b>jamais mis sur une carte</b>.</li>
<li>{new} : tirets et hachures. Conception seulement, rien n'est écrit.</li>
<li>Sans marque : du matériel, ou ce qui disparaît.</li>
<li><span class="dec">D5</span> : une proposition à discuter. Le lien mène à la {S:decisions}.</li></ul>`,
  `<p class="mut">Un toucher sur un bloc d'un schéma ne garde que ses liens. Un second toucher rend tout. Sur téléphone, les schémas larges glissent de côté. État du code : 29 décembre 2026. La page du système actuel : <a href="architecture_fr.html">architecture_fr.html</a>.</p>`,
  `<details><summary>Les mots de cette page</summary><ul>
<li><b>Tâche</b> : un programme qui tourne à côté des autres, avec sa propre mémoire de travail (sa <b>pile</b>). La plus haute <b>priorité</b> passe devant.</li>
<li><b>PSRAM</b> : 8 Mo de mémoire vive en plus, dans la puce, un peu plus lente.</li>
<li><b>NVS</b> : un rangement de petites valeurs en flash. <b>LittleFS</b> : un système de fichiers en flash.</li>
<li><b>Verrou</b> : un seul à la fois peut s'en servir. <b>File</b> : les demandes attendent leur tour, dans l'ordre.</li>
<li><b>Mutex</b> : un verrou de FreeRTOS qui a un propriétaire. <b>Section critique</b> (<code>portMUX</code>) : les interruptions du cœur sont masquées et l'autre cœur attend en tournant. Quelques microsecondes, jamais plus.</li>
<li><b>ISR</b> : routine d'interruption. <b>IRAM</b> : la RAM interne où vit le code qui doit tourner même quand la flash ne répond pas.</li>
<li><b>Drapeau</b>, <b>mot atomique</b> : une valeur qu'une tâche écrit d'un coup et que l'autre lit, sans attendre.</li>
<li><b>Photo</b> : la copie de l'état de la machine que l'écran affiche. <b>Brouillon</b> : le réglage en cours, pas encore pris.</li>
<li><b>Digest</b> : une preuve du mot de passe, sans l'envoyer sur le réseau.</li>
<li><b>SSR</b> : relais statique. <b>OPV</b> : la soupape qui limite la pression de la pompe. <b>CAL</b> : le poids de la tasse saisi à la main. <b>Clean</b> : le programme de nettoyage.</li></ul></details>`,
];

const INVENTORY = [
  ["Matériel et pilotes", [
    ["pc", "Bornes et mise en sécurité au démarrage", "<code>PinsXiao.h</code>, <code>PlatformXiao.cpp</code>. Compilé seulement"],
    ["pc", "Bus I2C et sa tâche", "Le tour de parole est testé au PC, le bus lui-même est compilé seulement"],
    ["pc", "Pression par l'ADS1115", "Fenêtres de 20 ms, testé au PC"],
    ["pc", "Boutons par l'expandeur AW9523", "Testé au PC"],
    ["pc", "Impulsions des débitmètres comptées par le matériel", "Testé au PC"],
    ["pc", "Fronts de l'encodeur datés par interruption", "La file est testée au PC, l'interruption est compilée seulement"],
    ["pc", "Mesure du niveau d'eau", "Testé au PC"],
    ["pc", "Console sur le port USB", "Compilé seulement"],
    ["pc", "Verrou du bus SPI, écran et sonde", "<code>SpiBus.h</code>. Les tours sont testés au PC avec les vrais dessins, le mutex est compilé seulement"],
    ["run", "Pilotes communs", "Sonde, dimmer, encodeur, boutons, filtre de pression, relais"],
  ]],
  ["Machine", [
    ["run", "Séquence du café", "<code>ExtractionController</code>"],
    ["run", "Régulation de pression et de débit"],
    ["run", "Régulateur LQG de la chaudière"],
    ["run", "Volume dans la tasse et arrêt anticipé", "Débitmètres ou balance"],
    ["run", "Apprentissages", "Retards d'arrêt, pertes, première goutte"],
    ["run", "Vapeur, refroidissement, veille"],
    ["run", "Sécurités communes", "Surpression, sonde, dimmer, absence d'eau"],
    ["pc", "Boutons perdus : tout s'arrête", "N'existe que sur l'ESP32. Testé au PC"],
    ["pc", "Interrupteur ON/OFF", "<code>MachineSwitch.h</code>, testé au PC"],
    ["pc", "Chauffe coupée après 1 s sans lecture de la sonde", "Testé au PC"],
  ]],
  ["Interface", [
    ["run", "Écrans, gestes, réglages", "Repris sans changement"],
    ["run", "Console", "Mêmes lettres, mêmes réponses"],
    ["new", "Contrôle et affichage en deux tâches", "{S:split}"],
    ["new", "Image complète en mémoire", "Un essai, {D:image}"],
    ["new", "Retrait des mécanismes de la R4", "{D:r4tricks}"],
  ]],
  ["Mémoire", [
    ["pc", "Partitions de 16 Mo", "<code>partitions_xiao_s3.csv</code>"],
    ["pc", "Réglages, journal et courbes en flash", "<code>FlashXiao.cpp</code>, <code>JournalXiao.cpp</code>, coupures testées au PC avec une fausse flash"],
    ["pc", "Profils en fichiers JSON", "Testé au PC"],
    ["pc", "Reprise des réglages de la R4", "<code>flash_backup.py</code>, testé au PC"],
    ["pc", "Sauvegarde de l'ESP32", "<code>flash_backup.py --esp32</code>, testé au PC. De temps en temps, et avant un changement de rangement des données"],
    ["pc", "Une courbe entière par café, 50 cafés", "<code>CurveFile.h</code>, un fichier chacune. Testé au PC"],
  ]],
  ["Réseau", [
    ["run", "Protocole de la balance", "<code>bridge/lib/TimemoreDot</code>, celui du pont"],
    ["run", "Page du journal", "La même page, moins l'envoi des profils"],
    ["pc", "Tâche de la balance", "Les règles sont testées au PC, la tâche est compilée seulement"],
    ["pc", "Wi-Fi", "Compilé seulement"],
    ["pc", "Serveur web et ses routes", "La liste des routes est vérifiée au PC"],
    ["pc", "Mise à jour par le réseau", "Les contrôles de l'image sont testés au PC"],
    ["pc", "Envoi et retrait de profils depuis la page"],
    ["new", "Retour automatique après une mise à jour ratée", "{D:rollback}"],
    ["new", "Passage au nom coffee-screen", "{D:name}"],
  ]],
];

const DIAGRAMS = {
  // ----- 1 -----
  before: {
    kind: "blocks", dir: "RIGHT", title: "Aujourd'hui : deux cartes reliées par un câble USB",
    text: "La R4 fait le café seule. Le pont tient la balance, le Wi-Fi et les mises à jour. Si le pont plante, le café continue.",
    nodes: {
      machine: ["ext", "hw", "Machine", "pompe, vanne, chaudière", "capteurs, boutons, écran"],
      r4: ["run", "ctl", "Nano R4", "contrôle, écran, console", "une seule boucle"],
      bridge: ["run", "br", "Pont ESP32", "Bluetooth, Wi-Fi, web", "met la R4 à jour"],
      scale: ["ext", "hw", "Balance", "Timemore Dot"],
      phone: ["ext", "mat", "Téléphone, PC", "page web, app"],
    },
    links: [["r4", "machine", "commande", "run", "<>"], ["r4", "bridge", "console par USB", "run", "<>"], ["scale", "bridge", "poids"], ["bridge", "phone", "Wi-Fi", "run", "<>"]],
  },
  after: {
    kind: "blocks", dir: "RIGHT", title: "Après : une seule carte",
    text: "Le cœur 1 fait le café. Le cœur 0 s'occupe du réseau. Le câble USB, le pont et la copie du journal disparaissent.",
    groups: [["br", "Un ESP32-S3", ["core1", "core0"]]],
    nodes: {
      machine: ["ext", "hw", "Machine", "pompe, vanne, chaudière", "capteurs, boutons, écran"],
      core1: ["pc", "ctl", "Cœur 1 : la machine", "contrôle, écran, console", "code de la R4 repris"],
      core0: ["pc", "br", "Cœur 0 : le réseau", "Bluetooth, Wi-Fi, web", "code du pont repris"],
      scale: ["ext", "hw", "Balance", "Timemore Dot"],
      phone: ["ext", "mat", "Téléphone, PC", "page web, app"],
    },
    links: [["core1", "machine", "commande", "pc", "<>"], ["core1", "core0", "copies en mémoire", "pc", "<>"], ["scale", "core0", "poids", "pc"], ["core0", "phone", "Wi-Fi", "pc", "<>"]],
  },
  // ----- 2 -----
  hardware: {
    kind: "blocks", dir: "RIGHT", title: "Ce que le logiciel voit du matériel",
    text: "Tout est du matériel, donc sans marque. Deux bus partagés : I2C (trois puces) et SPI (écran et sonde). Le reste a sa borne à lui.",
    groups: [["hw", "Bus I2C, 100 kHz", ["ads", "dimmer", "aw"]], ["hw", "Bus SPI", ["screen", "max"]], ["hw", "Bornes directes", ["ssr", "flow", "encoder", "level"]]],
    nodes: {
      esp: ["ext", "br", "XIAO ESP32-S3 Plus", "16 Mo de flash", "8 Mo de PSRAM", "20 bornes, toutes prises"],
      ads: ["ext", "hw", "ADS1115, 0x48", "convertisseur"],
      dimmer: ["ext", "hw", "Dimmer, 0x50", "puissance de la pompe"],
      aw: ["ext", "hw", "AW9523, 0x58", "expandeur de bornes"],
      screen: ["ext", "hw", "Écran rond", "240 × 240, 20 MHz"],
      max: ["ext", "hw", "MAX31865", "sonde, 1 MHz"],
      ssr: ["ext", "hw", "3 relais SSR", "pompe, chauffe, vanne"],
      flow: ["ext", "hw", "2 débitmètres", "entrée, sortie"],
      encoder: ["ext", "hw", "Encodeur", "2 fils"],
      level: ["ext", "hw", "HC-SR04P", "Trig/Écho ou I2C 0x57"],
      pressure: ["ext", "hw", "Capteur de pression", "0 à 12 bar"],
      contacts: ["ext", "hw", "Contacts", "marche, sélection", "vapeur, ON/OFF"],
      probe: ["ext", "hw", "Sonde de chaudière"],
    },
    links: [["esp", "ads", ""], ["esp", "dimmer", ""], ["esp", "aw", ""], ["esp", "screen", ""], ["esp", "max", ""], ["esp", "ssr", ""], ["esp", "flow", "", "run", "<"], ["esp", "encoder", "", "run", "<"], ["esp", "level", "", "run", "<>"],
      ["ads", "pressure", "", "run", "<"], ["aw", "contacts", "", "run", "<"], ["max", "probe", "", "run", "<"]],
  },
  // ----- 3 -----
  sides: {
    kind: "blocks", dir: "RIGHT", title: "Les quatre côtés de la machine",
    text: "Une flèche va de celui qui demande à celui qui répond. L'interface, le contrôle et la console viennent de la R4. Le réseau est écrit pour l'ESP32.",
    groups: [["ui", "Interface : user/", ["ui", "input", "display"]], ["ctl", "Contrôle : core/", ["control", "extraction", "pump", "boiler", "volume", "learning", "rules"]],
      ["con", "Console : console/", ["commands", "serial"]], ["br", "Réseau : link/", ["link", "scale", "web", "wifi", "updates", "profilesweb"]]],
    nodes: {
      app: ["run", "mat", "CoffeeMachine", "tient l'ordre du passage"],
      ui: ["run", "ui", "UserInterface", "réglage en cours"], input: ["run", "ui", "UserInput", "gestes"], display: ["run", "ui", "ScreenController", "dessin"],
      control: ["run", "ctl", "MachineControl", "possède le contrôle"], extraction: ["run", "ctl", "ExtractionController", "étapes du café"], pump: ["run", "ctl", "PumpController", "pression, débit"],
      boiler: ["run", "ctl", "HeaterController", "LQG"], volume: ["run", "ctl", "CupCounter", "volume, poids"], learning: ["run", "ctl", "ShotLearning", "apprentissages"], rules: ["run", "ctl", "SafetyRules", "règles des défauts"],
      commands: ["run", "con", "ConsoleCommands", "répond"], serial: ["run", "con", "SerialConsole", "lit les lignes"],
      link: ["pc", "br", "LinkXiao", "seul contact avec la boucle"], scale: ["pc", "br", "ScaleXiao", "balance"], web: ["pc", "br", "WebXiao", "pages et routes"], wifi: ["pc", "br", "WifiXiao", "connexion, heure"],
      updates: ["pc", "br", "UpdatesXiao", "mises à jour"], profilesweb: ["pc", "br", "ProfilesXiao", "envoi de profils"],
    },
    links: [["app", "ui", ""], ["app", "control", ""], ["app", "commands", ""], ["app", "link", "", "pc"], ["ui", "input", ""], ["ui", "display", ""], ["commands", "serial", ""], ["control", "extraction", ""], ["control", "boiler", ""],
      ["control", "learning", ""], ["control", "rules", ""], ["extraction", "pump", ""], ["extraction", "volume", ""], ["link", "scale", "", "pc"], ["link", "web", "", "pc"], ["web", "wifi", "", "pc"], ["web", "updates", "", "pc"], ["web", "profilesweb", "", "pc"]],
  },
  below: {
    kind: "blocks", title: "Sous les côtés : pilotes, carte, mémoire",
    text: "C'est ici que l'ESP32 remplace la R4. Les pilotes ne changent pas. Ce qu'ils appellent en dessous est réécrit.",
    groups: [["mat", "Au-dessus", ["ui", "control", "web"]], ["hw", "Pilotes : hw/drivers/", ["dbuttons", "dsensors", "dpump"]], ["sto", "Mémoire : core/storage/", ["store", "files", "flashx"]], ["hw", "Carte : hw/platform/xiao_s3/", ["edges", "i2c", "pulses"]]],
    nodes: {
      ui: ["run", "ui", "Interface"], control: ["run", "ctl", "Contrôle"], web: ["pc", "br", "Réseau"],
      dbuttons: ["run", "hw", "Encodeur, boutons"], dsensors: ["run", "hw", "Capteurs", "pression, débit"], dpump: ["run", "hw", "Dimmer"],
      store: ["run", "sto", "SettingsStore, Journal", "réglages, cafés"], files: ["pc", "sto", "ProfileFilesXiao", "profils JSON"], flashx: ["pc", "sto", "FlashXiao", "zones en flash"],
      edges: ["pc", "hw", "EncoderXiao", "fronts datés"], i2c: ["pc", "hw", "I2cTask", "bus I2C"], pulses: ["pc", "hw", "PulsesXiao", "compteurs"],
    },
    links: [["ui", "dbuttons", ""], ["control", "dsensors", ""], ["control", "dpump", ""], ["control", "store", ""], ["web", "files", "", "pc"], ["store", "flashx", "", "pc"],
      ["dbuttons", "edges", "", "pc"], ["dbuttons", "i2c", "", "pc"], ["dsensors", "i2c", "", "pc"], ["dsensors", "pulses", "", "pc"], ["dpump", "i2c", "", "pc"]],
  },
  // ----- 4 -----
  tasksnow: {
    kind: "blocks", dir: "RIGHT", title: "Les tâches écrites, et ce qu'elles échangent",
    text: "À gauche, ce qui sert la boucle au millième de seconde. À droite, le réseau, qu'elle n'attend pas, sauf pour la flash ({S:flash}). Double flèche : ce qui va à droite / ce qui revient. Le détail est dans la table « Qui écrit, qui lit ».",
    groups: [["ctl", "Cœur 1", ["timer", "i2c", "encoder", "loop"]], ["br", "Cœur 0", ["scale", "web", "watch", "radio"]]],
    nodes: {
      timer: ["pc", "hw", "Minuterie", "interruption, 2,5 ms"],
      i2c: ["pc", "hw", "i2c", "priorité 20"],
      encoder: ["pc", "hw", "Fronts encodeur", "interruption"],
      loop: ["pc", "ctl", "Boucle principale", "priorité 1", "contrôle, écran, console"],
      scale: ["pc", "br", "scale", "priorité 3"],
      web: ["pc", "br", "web", "priorité 1", "serveur, Wi-Fi, fichiers"],
      watch: ["pc", "br", "webwatch", "priorité 2"],
      radio: ["ext", "hw", "Wi-Fi, Bluetooth", "tâches du système"],
    },
    links: [["timer", "i2c", "", "pc"], ["i2c", "loop", "mesures / dimmer", "pc", "<>"], ["encoder", "loop", "fronts datés", "pc"], ["loop", "scale", "tare / poids", "pc", "<>"], ["loop", "web", "textes / lignes", "pc", "<>"],
      ["loop", "watch", "redémarrage voulu", "pc", "<"], ["scale", "radio", "", "pc", "<>"], ["web", "radio", "", "pc", "<>"]],
  },
  slot: {
    kind: "time", title: "Un créneau du bus I2C : 2,5 ms", from: 0, to: 2.5, scale: 330, left: 130, laneH: 56,
    text: "Durées calculées à 100 kHz, à mesurer sur la carte. Exemple avec un ordre au dimmer. La boucle n'attend pas : c'est le matériel qui envoie les bits. Huit lectures font une fenêtre de pression de 20 ms, soit une période du secteur.",
    ticks: [[0, "0"], [0.5, "0,5"], [1, "1"], [1.5, "1,5"], [2, "2"], [2.5, "2,5 ms"]],
    lanes: [
      ["Bus I2C|tâche i2c", [0, 0.48, "pc", "hw", "Lit la|pression"], [0.48, 0.78, "pc", "con", "Ordre au|dimmer"], [0.78, 2.5, "ext", "mat", "Libre"]],
      ["Boucle", [0, 2.5, "pc", "ctl", "Travaille, interrompue quelques instants entre deux échanges"]],
    ],
  },
  passnow: {
    kind: "time", title: "Un passage de la boucle, dans l'ordre", from: 0, to: 10, scale: 104, left: 120, laneH: 62,
    text: "L'ordre est exact, les largeurs ne disent rien des durées. Hors dessin et écriture en flash, un passage dure moins d'une milliseconde sur la R4. Un dessin peut monter à quelques dizaines de millisecondes : c'est ce que les deux tâches ({S:split}) régleront.",
    ticks: [[0, "début"], [10, "fin"]],
    lanes: [
      ["Contrôle", [2, 3, "run", "ctl", "Pression|et sécurité"], [3, 4, "run", "ctl", "Débit|café"], [4, 5, "run", "ctl", "Dimmer|contacts"], [6, 7, "run", "ctl", "Sonde|chauffe"], [7, 8, "run", "ctl", "Photo|de l'état"]],
      ["Interface", [1, 2, "run", "ui", "Gestes"], [8, 9, "run", "ui", "Dessin"]],
      ["Reste", [0, 1, "run", "con", "Console|poids"], [5, 6, "run", "sto", "Écriture|en flash"], [9, 10, "pc", "br", "Informe|le réseau"]],
    ],
  },
  // ----- 5 -----
  taskssplit: {
    kind: "blocks", dir: "RIGHT", title: "Proposition : contrôle et affichage séparés",
    text: "Le contrôle passe devant l'affichage dès qu'il a du travail. Il ne l'attend jamais. Tout ce qui se croise est une copie.",
    groups: [["ctl", "Cœur 1", ["i2c", "control", "display", "spi"]], ["br", "Cœur 0", ["net"]]],
    nodes: {
      i2c: ["pc", "hw", "i2c", "priorité 20"],
      control: ["new", "ctl", "Contrôle", "priorité 10, toutes les 5 ms", "mesure, décide, commande"],
      display: ["new", "ui", "Affichage", "priorité 1", "gestes et dessin"],
      spi: ["pc", "hw", "Verrou du bus SPI", "écran ou sonde"],
      net: ["pc", "br", "Réseau", "balance, web, Wi-Fi"],
    },
    links: [["i2c", "control", "mesures / dimmer", "new", "<>"], ["control", "display", "photo de l'état", "new"], ["display", "control", "demandes, une file", "new"],
      ["display", "spi", "prend par bandes", "pc"], ["control", "spi", "essaie sans attendre", "pc"], ["control", "net", "textes / poids, lignes", "new", "<>"]],
  },
  splittime: {
    kind: "time", title: "Un dessin long ne retarde plus la pompe", from: 0, to: 40, scale: 25, left: 116, laneH: 56, marks: [[22, "Appui confirmé (après 30 ms d'anti-rebond) : pris au tour suivant"]],
    text: "Exemple sur 40 ms. Le contrôle passe toutes les 5 ms, très brièvement (largeur grossie). L'affichage reprend son dessin où il en était.",
    ticks: [[0, "0"], [10, "10"], [20, "20"], [30, "30"], [40, "40 ms"]],
    lanes: [
      ["Contrôle", ...[0, 5, 10, 15, 20, 25, 30, 35].map((t) => [t, t + 1.4, "new", "ctl", t === 25 ? "3" : t === 20 ? "2" : "1"])],
      ["Affichage", ...[0, 5, 10, 15, 20, 25, 30].map((t) => [t + 1.4, t + 5, "new", "ui", t === 0 ? "Dessin" : "suite"]), [36.4, 40, "new", "ui", "Gestes"]],
    ],
  },
  spitime: {
    kind: "time", title: "La sonde trouve le bus occupé", from: 0, to: 12, scale: 84, left: 116, laneH: 56, marks: [[1, "Essai raté : drapeau « sonde en attente »"], [6, "Tour suivant : le bus est libre, la sonde est lue"]],
    text: "Exemple à 20 MHz, durées calculées. Le contrôle ne s'arrête jamais : il repasse 5 ms après. L'affichage perd 4 ms de dessin, quatre fois par seconde au plus.",
    ticks: [[0, "0"], [2, "2"], [4, "4"], [6, "6"], [8, "8"], [10, "10"], [12, "12 ms"]],
    lanes: [
      ["Contrôle|priorité 10", [1, 1.6, "pc", "ctl", "essai"], [6, 6.6, "pc", "ctl", "lit"], [11, 11.6, "new", "ctl", "tour"]],
      ["Affichage|priorité 1", [0, 1, "pc", "ui", "bande"], [1.6, 2.6, "pc", "ui", "bande"], [2.6, 6, "ext", "mat", "laisse le bus libre"], [6.6, 8.6, "pc", "ui", "bande suivante"], [8.6, 10.6, "pc", "ui", "bande"]],
      ["Mutex|du bus SPI", [0, 2.6, "pc", "ui", "pris par l'affichage"], [6, 6.6, "pc", "ctl", "sonde"], [6.6, 10.6, "pc", "ui", "affichage : personne n'attend, il le garde"]],
    ],
  },
  pushedit: {
    kind: "sequence", title: "Marche appuyée pendant un réglage", gap: 290,
    text: "L'affichage donne le réglage en cours à chaque cran, pas seulement à la fin. À l'appui, le contrôle a déjà la valeur affichée et la pompe part tout de suite.",
    actors: [["user", "ext", "mat", "Utilisateur"], ["display", "new", "ui", "Affichage"], ["control", "new", "ctl", "Contrôle"]],
    steps: [
      ["user", "display", "tourne l'encodeur : 36 puis 37 g"], ["display", "control", "brouillon : 37 g (dans la file)", "new"], ["control", null, "garde le brouillon,|sans l'appliquer", "new"],
      ["user", "control", "appuie sur marche"], ["control", null, "1. vide la file|2. applique 37 g|3. lance la pompe", "new"], ["control", "display", "photo : café en cours, réglage pris", "new"], ["display", null, "quitte le réglage,|montre le café", "new"],
    ],
  },
  // ----- 6 -----
  loops: {
    kind: "blocks", dir: "RIGHT", title: "Mesure, régulation, action",
    text: "Un seul pont entre l'eau et la chauffe : le LQG sait combien d'eau froide entre. Avec l'ESP32, seule la mesure change. Les régulateurs sont ceux de la R4.",
    groups: [["hw", "Mesure", ["press", "flow", "weight", "temp"]], ["ctl", "Calcul", ["kalman", "cup", "lqg", "reg", "limit", "stop"]], ["hw", "Action", ["dim", "ssr", "heat"]]],
    nodes: {
      press: ["pc", "hw", "Pression", "fenêtre de 20 ms"],
      flow: ["pc", "hw", "Impulsions", "toutes les 250 ms"],
      weight: ["pc", "br", "Poids", "10 par seconde"],
      temp: ["run", "hw", "Sonde", "toutes les 250 ms"],
      kalman: ["run", "ctl", "Filtre de Kalman", "pression et pente"],
      reg: ["run", "ctl", "Régulateur de pression", "toutes les 50 ms"],
      limit: ["run", "ctl", "Limite de débit", "sur 1 s"],
      cup: ["run", "ctl", "Volume en tasse", "entrée − sortie − perte"],
      stop: ["run", "ctl", "Arrêt anticipé", "retard appris"],
      lqg: ["run", "ctl", "LQG de la chaudière", "toutes les 250 ms"],
      dim: ["run", "hw", "Dimmer", "au plus toutes les 200 ms"],
      ssr: ["run", "hw", "SSR pompe et vanne"],
      heat: ["run", "hw", "SSR chauffe", "fenêtre de 1 s"],
    },
    links: [["press", "kalman", "", "pc"], ["kalman", "reg", ""], ["reg", "dim", "niveau"], ["flow", "limit", "", "pc"], ["limit", "dim", "plafond"], ["flow", "cup", "", "pc"], ["weight", "cup", "remplace le calcul", "pc"], ["cup", "stop", ""], ["stop", "ssr", "arrêt"],
      ["temp", "lqg", ""], ["lqg", "heat", "part de 1 s"], ["flow", "lqg", "eau qui entre"]],
  },
  // ----- 7 -----
  flash: {
    kind: "memory", title: "La flash de 16 Mo",
    text: "Les hauteurs ne suivent pas les tailles. Cette table ne se change qu'avec un câble USB : une mise à jour par le réseau remplace le programme, pas la table.",
    zones: [
      ["0x9000", "20 Ko", "pc", "sto", "nvs", "Wi-Fi, clés Bluetooth"], ["0xE000", "8 Ko", "pc", "sto", "otadata", "quel programme démarre"], ["0x10000", "4 Mo", "pc", "ctl", "app0", "programme A"], ["0x410000", "4 Mo", "pc", "ctl", "app1", "programme B"],
      ["0x810000", "64 Ko", "pc", "sto", "machine", "réglages, appris, démarrages, noms"], ["0x820000", "7,8 Mo", "pc", "sto", "spiffs (LittleFS)", "journal, courbes, profils, app"], ["0xFF0000", "64 Ko", "pc", "hw", "coredump", "trace d'un plantage"],
    ],
  },
  write: {
    kind: "time", title: "Pourquoi on n'écrit pas pendant un café", from: 0, to: 10, scale: 100, left: 130, laneH: 56, marks: [[3, "L'écriture commence"], [7, "Elle finit"]],
    text: "Le programme est lu dans la même flash. Pendant qu'elle écrit, elle ne répond plus et les deux cœurs s'arrêtent. Seules les interruptions en IRAM continuent, et le compteur matériel des débitmètres. Durée par bloc : quelques dizaines de ms attendues, à mesurer.",
    ticks: [[0, "sans échelle"]],
    lanes: [
      ["Cœur 1", [0, 3, "pc", "ctl", "Boucle, i2c"], [3, 7, "ext", "mat", "Arrêté"], [7, 10, "pc", "ctl", "Reprend"]],
      ["Cœur 0", [0, 3, "pc", "br", "Réseau"], [3, 7, "ext", "mat", "Arrêté"], [7, 10, "pc", "br", "Reprend"]],
      ["Interruptions", [0, 10, "pc", "hw", "Encodeur, minuterie, compteurs d'impulsions : continuent (à vérifier sur la carte)"]],
    ],
  },
  // ----- 8 -----
  boot: {
    kind: "sequence", title: "Le démarrage", gap: 290,
    text: "Les relais sont coupés avant tout le reste. Le réseau vient en dernier : la machine est utilisable sans lui.",
    actors: [["hw", "ext", "hw", "Relais, capteurs"], ["loop", "pc", "ctl", "Boucle"], ["net", "pc", "br", "Réseau"]],
    steps: [
      ["hw", null, "résistances : relais coupés"], ["loop", "hw", "sorties à 0", "pc"], ["loop", null, "bus SPI, port USB,|service d'interruptions (IRAM)", "pc"], ["loop", null, "tâche i2c créée", "pc"], ["loop", null, "cause du redémarrage|profils, réglages", "pc"], ["hw", "loop", "contacts (100 ms au plus)", "pc"], ["loop", null, "machine ON : accueil 2 s|machine OFF : écran noir", "pc"],
      ["loop", "hw", "sonde (100 ms), débit, pression", "pc"], ["loop", "net", "tâches web et webwatch créées", "pc"], ["net", null, "attend : verrou d'écriture fermé", "pc"], ["loop", null, "chien de garde armé : 6 s", "pc"], ["loop", "net", "premier passage : verrou ouvert", "pc"], ["net", null, "Wi-Fi, puis balance,|puis serveur", "pc"],
    ],
  },
  onoff: {
    kind: "blocks", dir: "RIGHT", title: "Éteindre et rallumer",
    text: "La carte reste alimentée quand la machine est éteinte. Rallumer redémarre la carte : c'est ce qui efface les défauts verrouillés, comme sur la R4 aujourd'hui.",
    nodes: {
      on: ["pc", "ctl", "Machine ON", "tout marche"],
      off: ["pc", "ctl", "Machine OFF", "rien ne coule ni ne chauffe", "écran noir, réseau en marche"],
      flush: ["pc", "sto", "Fin des écritures", "5 s au plus"],
      reboot: ["pc", "hw", "Redémarrage", "défauts effacés"],
      lost: ["pc", "hw", "Boutons perdus", "la position reste la dernière lue"],
    },
    links: [["on", "off", "contact ouvert 100 ms", "pc"], ["off", "flush", "contact fermé", "pc"], ["flush", "reboot", "", "pc"], ["on", "reboot", "", "pc", "<"], ["on", "lost", "ce n'est pas un OFF", "pc"]],
  },
  states: {
    kind: "blocks", dir: "RIGHT", title: "Les étapes d'un café",
    text: "Même séquence que sur la R4. Dans chaque étape avec pompe, l'absence d'eau met en pause, et la surpression arrête tout.",
    nodes: {
      idle: ["run", "ctl", "Repos", "pompe et vanne coupées"],
      pre: ["run", "ctl", "Pré-infusion", "pompe et vanne"],
      wait: ["run", "ctl", "Attente", "vanne seule"],
      run: ["run", "ctl", "Extraction", "pompe et vanne"],
      settle: ["run", "ctl", "Dernières gouttes", "2 s au débit, 5 s à la balance"],
      keep: ["run", "sto", "Mise en mémoire", "journal, appris, courbe"],
    },
    links: [["idle", "pre", "marche"], ["pre", "wait", ""], ["wait", "run", ""], ["pre", "run", "sans attente"], ["run", "settle", "but ou appui"], ["run", "keep", "120 s, sans mesure des gouttes"], ["settle", "keep", ""], ["idle", "keep", "", "run", "<"]],
  },
  coffee: {
    kind: "sequence", title: "Un café avec la balance", gap: 262,
    text: "La pompe n'attend pas la tare. Tout ce qui écrit en flash attend la fin des gouttes.",
    actors: [["user", "ext", "mat", "Utilisateur"], ["loop", "pc", "ctl", "Boucle"], ["scale", "pc", "br", "Tâche balance"], ["dot", "ext", "hw", "Balance"]],
    steps: [
      ["user", "loop", "appuie sur marche"], ["loop", null, "refus éventuels (défaut, eau)", "run"], ["loop", "scale", "tare demandée", "pc"], ["loop", null, "réglages écrits s'ils attendent,|puis pompe en marche", "run"], ["scale", "dot", "tare", "run"],
      ["dot", "scale", "poids, 10 par seconde", "run"], ["scale", "loop", "le dernier poids", "pc"], ["loop", null, "arrêt un peu avant le but,|selon le retard appris", "run"], ["loop", null, "5 s : dernières gouttes", "run"], ["loop", null, "une écriture par passage :|journal, appris, courbe", "run"],
    ],
  },
  // ----- 9 -----
  network: {
    kind: "blocks", dir: "RIGHT", title: "Ce qui passe par le réseau",
    text: "Tout entre par le serveur web, sauf la balance. Une demande qui peut faire couler de l'eau suit le même chemin qu'une ligne tapée sur le port USB, avec les mêmes refus.",
    nodes: {
      page: ["run", "mat", "Page du journal", "cafés, réglages, profils"],
      app: ["run", "mat", "App Android", "ouvre la page"],
      pc: ["run", "mat", "Scripts du PC", "check.sh, sauvegarde"],
      dot: ["ext", "hw", "Balance"],
      server: ["pc", "br", "Serveur web", "une demande à la fois"],
      guard: ["pc", "br", "Contrôles", "nom, en-tête, mot de passe"],
      mailbox: ["pc", "con", "Boîte d'une ligne", "reprise après 6 s"],
      ring: ["pc", "con", "Texte de la console", "512 Ko en PSRAM"],
      upload: ["pc", "sto", "Mise à jour", "programme ou app"],
      profiles: ["pc", "sto", "Profils", "vérifiés, puis au repos"],
      scale: ["pc", "br", "Tâche balance"],
      loop: ["pc", "ctl", "Boucle"],
    },
    links: [["page", "server", "", "pc", "<>"], ["app", "server", "", "pc", "<>"], ["pc", "server", "", "pc", "<>"], ["server", "guard", "", "pc"], ["guard", "mailbox", "commande", "pc"], ["guard", "upload", "", "pc"], ["guard", "profiles", "", "pc"],
      ["mailbox", "loop", "", "pc"], ["loop", "ring", "réponses", "pc"], ["server", "ring", "relit", "pc"], ["profiles", "loop", "changement", "pc"], ["dot", "scale", "", "pc", "<>"], ["scale", "loop", "poids", "pc"]],
  },
  update: {
    kind: "sequence", title: "Une mise à jour par le Wi-Fi", gap: 280,
    text: "Le programme en service n'est jamais touché. Une coupure de courant avant le redémarrage laisse l'ancien. Un café lancé pendant l'envoi fait abandonner l'envoi.",
    actors: [["pc", "ext", "mat", "PC"], ["web", "pc", "br", "Serveur web"], ["flash", "pc", "sto", "Partition libre"], ["loop", "pc", "ctl", "Boucle"]],
    steps: [
      ["pc", "web", "envoi, avec mot de passe", "pc"], ["web", null, "refus si la machine travaille", "pc"], ["web", "flash", "petits morceaux (1,4 Ko)", "pc"], ["web", null, "vérifie l'image, la puce|et le nom de la carte", "pc"], ["web", null, "demande un redémarrage", "pc"],
      ["loop", null, "attend le repos :|10 s sans geste, aucun défaut", "pc"], ["loop", "flash", "choisie, puis redémarrage", "pc"], ["loop", null, "Wi-Fi absent ?|retour automatique", "new"],
    ],
  },
  // ----- 11 -----
  plan: {
    kind: "blocks", title: "Du retrait du pont aux derniers essais",
    text: "Proposition d'ordre. Le pont part en premier, sa carte devient celle de la machine. À tout moment, remettre la R4 suffit pour refaire du café, avec le NANO comme pont si sa radio porte assez loin, sinon sans balance ni Wi-Fi.",
    nodes: {
      code: ["pc", "ctl", "Étapes 1 à 4 écrites", "carte, flash, ON/OFF, réseau"],
      bench: ["new", "hw", "1. Établi, sans 230 V", "bornes, bus, relais sur LED"],
      crash: ["new", "hw", "2. Plantage provoqué", "les relais retombent"],
      water: ["new", "ctl", "3. Dans la machine", "eau froide, puis chauffe"],
      log: ["run", "br", "Journal du pont", "quelques semaines"],
      choice: ["new", "mat", "Des plantages ?", "décision D@onechip"],
      take: ["pc", "br", "Le pont est retiré", "copié, puis effacé"],
      coffee: ["new", "ctl", "4. Premiers cafés", "R4 gardée prête"],
      split: ["new", "ui", "5. Deux tâches", "contrôle et affichage"],
      image: ["new", "ui", "6. Image en mémoire", "essai"],
    },
    links: [["log", "choice", "", "new"], ["choice", "take", "aucun : on peut", "new"], ["code", "take", "", "new"], ["take", "bench", "", "new"], ["bench", "crash", "", "new"], ["crash", "water", "", "new"], ["water", "coffee", "", "new"], ["coffee", "split", "", "new"], ["split", "image", "", "new"]],
  },
};

const SECTIONS = [
  {id: "bilan", title: "Où en est le portage", items: [
    `<p>Le portage se lit en trois tas : ce qui sert déjà, ce qui est écrit et attend une carte, ce qui reste à concevoir.</p>`,
    ["inventory"],
    `<p>À savoir aussi : les pièces écrites pour l'ESP32 ne sont pas toutes au même point. Ce qui touche directement une puce ne peut être que <b>compilé</b>. La logique autour est <b>testée au PC</b>.</p>`,
  ]},
  {id: "vue", title: "Vue d'ensemble", items: [
    ["fig", "before"], ["fig", "after"],
    ["list", ["Pièce", "Ce qu'elle devient"], [
      ["Contrôle, régulations, écrans, console", "Repris tels quels. Les deux cartes compilent les mêmes fichiers."],
      ["Protocole de la balance, journal des événements, page web", "Repris du pont, sans copie : <code>machine/</code> compile les fichiers de <code>bridge/</code>."],
      ["Accès aux bornes, au bus, aux compteurs, à la flash", "Réécrits pour l'ESP32 (<code>hw/platform/xiao_s3/</code>, <code>core/storage/*Xiao*</code>)."],
      ["Nano R4, câble USB, mise à jour de la R4 par le pont", "Disparaissent."],
      ["Copie du journal dans le pont, passerelle de console", "Disparaissent : le serveur lit la machine directement."],
    ]],
    ["p", "new", "<b>Une chose se perd.</b> Aujourd'hui, un plantage du réseau ne touche pas le café : il est sur une autre carte. Sur une seule carte, il redémarre tout. Faut-il l'accepter tout de suite ? {D:onechip}"],
  ]},
  {id: "materiel", title: "Le matériel vu du logiciel", items: [
    ["fig", "hardware"],
    ["h", "pc", "Les bornes"],
    ["table", ["Borne", "Rôle", "Qui s'en sert"], [
      ["pc", "6, 7, 8", "SSR pompe, chauffe, vanne", "Le contrôle, par <code>DigitalOutput</code>"],
      ["pc", "40, 41", "I2C : données, horloge", "La tâche i2c, elle seule"],
      ["pc", "3", "Interruption de l'expandeur", "Lue à chaque créneau, pas en interruption"],
      ["pc", "11, 12, 13", "SPI : MOSI, horloge, MISO", "Écran et sonde"],
      ["pc", "42, 9, 43, 10", "Écran : sélection, données ou commande, reset, éclairage", "L'affichage"],
      ["pc", "38", "Sélection de la sonde", "Le contrôle"],
      ["pc", "44, 39", "Débitmètres entrée, sortie", "Compteurs matériels, sans interruption par impulsion"],
      ["pc", "4, 5", "Encodeur", "Interruption à chaque front"],
      ["pc", "1, 2", "Niveau d'eau : une mesure", "Au repos seulement, toutes les 2 s. Trig/Écho (J11) ou I2C (J10) : le programme trouve seul lequel répond"],
    ]],
    `<p>Les 20 bornes sont prises. Un capteur de plus passera par l'expandeur ou par une des deux entrées libres du convertisseur.</p>`,
    ["h", "pc", "Au démarrage et au plantage"],
    `<ul><li>Bornes flottantes : des résistances gardent les trois SSR coupés.</li><li>Premier travail du programme : mettre les sorties à 0.</li><li>Plantage : les bornes gardent leur niveau. Le programme coupe donc les SSR lui-même, dans la routine de plantage.</li></ul>`,
    ["h", "pc", "L'alimentation"],
    `<p>La carte reste sous tension en permanence. L'interrupteur ON/OFF de la machine n'est plus qu'un contact lu par l'expandeur (fermé = ON). Un fil débranché se lit OFF.</p>`,
    ["p", "pc", "L'écran est commandé à 20 MHz pour le premier démarrage : son ruban fait 20 cm, et les documents de la carte conseillent 20 à 27 MHz pour commencer. 40 MHz sera essayé quand l'image est propre. La sonde, sur le même bus, garde son 1 MHz."],
  ]},
  {id: "couches", title: "Les couches et les modules", items: [
    ["fig", "sides"],
    `<p>Trois côtés ne se connaissent pas : l'interface, le contrôle, la console. Ils se parlent par des données simples (<code>common/model/</code>). Un script, <code>check_layers.sh</code>, refuse tout lien interdit.</p>`,
    `<p>Le réseau est un quatrième côté. Il ne touche ni au contrôle ni à l'interface : il passe par <code>MachineLink.h</code>, et dépose les profils dans la mémoire (<code>ProfileFilesXiao</code>).</p>`,
    ["fig", "below"],
    `<p><code>PlatformXiao</code> complète la carte : mise en sécurité des sorties, chien de garde, cause du redémarrage.</p>`,
  ]},
  {id: "taches", title: "Les tâches et leurs échanges", items: [
    `<p>C'est le découpage écrit aujourd'hui : une seule boucle pour la machine, comme sur la R4.</p>`,
    ["fig", "tasksnow"],
    ["table", ["Tâche", "Cœur", "Priorité", "Ce qui la réveille", "Pile", "Chien de garde", "Ce qu'elle peut attendre"], [
      ["pc", "<code>loopTask</code>, la boucle", "1", "1", "Rien : elle ne dort jamais", "16 Ko", "Oui, 6 s", "Le bus I2C : 20 ms. La console : 100 ms par passage si la pompe tourne, 1 s sinon. La flash : le temps du bloc"],
      ["pc", "<code>i2c</code>", "1", "20", "Le top de 2,5 ms, ou une demande de la boucle. Sinon 10 ms", "4 Ko", "Oui, 6 s", "Une transaction : 3,3 ms si l'horloge du bus se fige. Environ 45 ms si le périphérique ne donne plus d'interruption"],
      ["pc", "<code>scale</code>, la balance", "0", "3", "Une tare, sinon 10 ms", "8 Ko", "Non", "Une connexion : quelques secondes"],
      ["pc", "<code>webwatch</code>", "0", "2", "1 s", "3 Ko", "Non", "Rien"],
      ["pc", "<code>web</code>, le serveur", "0", "1", "2 ms de pause par tour", "12 Ko", "Non : <code>webwatch</code>, 60 s", "Le navigateur : 60 s par réponse. Un envoi muet : sans limite, d'où <code>webwatch</code>"],
    ]],
    `<p>FreeRTOS est préemptif, avec un tic de 1 ms : la tâche prête de plus haute priorité tourne, cœur par cœur. La boucle ne dort jamais, donc la tâche de repos du cœur 1 ne tourne jamais. Sans effet ici : le chien de garde ne la surveille pas. Les piles sont à mesurer sur la carte.</p>`,
    `<p>Autour, les tâches du système. Presque toutes passent devant nos tâches du cœur 0 :</p>`,
    ["list", ["Tâche du système", "Cœur", "Priorité", "Pile"], [
      ["Écriture en flash, sur l'autre cœur (<code>ipc</code>)", "0 et 1", "24, le temps de l'écriture", "1 Ko"],
      ["Contrôleur Bluetooth ; pilote Wi-Fi", "0", "23 (Wi-Fi : d'après la documentation)", "non relevée"],
      ["<code>esp_timer</code>", "0", "22", "4 Ko"],
      ["Bluetooth, côté programme (<code>nimble_host</code>)", "0", "21", "4 Ko"],
      ["Événements réseau (<code>arduino_events</code>)", "0", "19", "4 Ko"],
      ["TCP/IP (<code>tcpip</code>)", "0", "18", "2,5 Ko"],
      ["Nom sur le réseau (<code>mdns</code>)", "0", "1", "4 Ko"],
    ]],
    `<p>Valeurs lues dans le socle installé (Arduino 2.0.17, ESP-IDF 4.4). Le socle met les événements réseau sur le cœur 1 pour cette carte ; nous les remettons sur le cœur 0.</p>`,
    ["h", "pc", "Le créneau du bus I2C"],
    ["fig", "slot"],
    ["code", "pc", "Un tour de la tâche i2c", `xTaskNotifyWait(0, tous, &reveil, 10 ms)      // TOP de la minuterie, ou DEMANDE de la boucle
esp_task_wdt_reset()
si nouveau créneau :
    si moins de 1 ms de retard : lit la dernière conversion   // 0,48 ms ; l'ADS1115 convertit sans arrêt
        une fois par fenêtre : relit sa configuration         // 0,48 ms de plus
        deux fois par seconde : va lire le 5 V, puis revient  // 5 lectures perdues sur 2 fenêtres, remplacées
si une demande attend et que l'expandeur a moins de 10 ms de retard :
    sert la demande                                      // le dimmer, 0,3 ms
sinon si l'expandeur est dû (borne INT basse, ou 10 ms écoulées) :
    lit les contacts                                     // 0,96 ms`],
    `<p>Le pilote d'ESP-IDF fait dormir la tâche pendant l'échange : la boucle continue. Après la pression, le créneau n'a de place que pour un seul autre échange. Le retard de 10 ms qui change l'ordre empêche le dimmer d'affamer les boutons, et l'inverse.</p><p>Le bus est pris un peu moins de la moitié du temps. Un créneau manqué est compté comme une lecture ratée ; cinq fenêtres mauvaises de suite (100 ms) font un défaut de pression.</p><p>Si le périphérique I2C perd une interruption, le pilote laisse la tâche dormir 1 s, quel que soit le délai demandé. La boucle le voit et la réveille (<code>xTaskAbortDelay()</code>) : le pilote remet le périphérique à zéro, quelques lectures sont perdues, le café continue. Si le bus reste mort, le dimmer garde son niveau, et la pompe s'arrête au bout de 0,5 s sans boutons. Pendant cette demi-seconde le bouton marche n'arrête rien.</p>`,
    ["code", "pc", "La boucle donne un ordre au dimmer", `portENTER_CRITICAL : dépose la demande (8 octets au plus) et prend un numéro
xTaskNotify(i2c, DEMANDE)                      // réveille la tâche tout de suite
répète :
    portENTER_CRITICAL : ma réponse est là ? la prend, fini
                         20 ms passées ? abandonne, échec
    xSemaphoreTake(repondu, ce qui reste des 20 ms)`],
    `<p>Ici le sémaphore est binaire : il réveille, il ne protège rien. La donnée est sous la section critique. Le numéro empêche de prendre la réponse d'une demande abandonnée pour celle de la suivante. Normalement la boucle attend environ 3 ms (calcul).</p>`,
    ["h", "pc", "Les interruptions"],
    ["table", ["Source", "Ce que fait la routine", "Pendant une écriture en flash"], [
      ["pc", "Minuterie du groupe 1, toutes les 2,5 ms, rechargée par le matériel", "Compte le top, prend l'heure, réveille la tâche i2c", "Continue : IRAM. La tâche, elle, attend. Elle retrouve ensuite le bon créneau"],
      ["pc", "Encodeur, bornes 4 et 5, chaque front", "Lit les deux lignes d'un coup, note l'heure, range dans un anneau de 256 fronts (64 crans)", "Continue : IRAM"],
      ["pc", "Écho du niveau d'eau, borne 2", "Date le début et la fin. Trois passages par mesure au plus", "Continue : IRAM"],
      ["pc", "Débitmètres, bornes 44 et 39", "<b>Aucune routine.</b> Le compteur matériel (PCNT) compte les fronts descendants et ignore moins de 10 µs", "Continue : c'est du matériel"],
      ["pc", "Pilote I2C", "Celle d'ESP-IDF", "Suspendue. L'échange en cours peut rater : la lecture est perdue, pas la suite"],
    ]],
    `<p>Le compteur de débit va de 0 à 32 766 et n'est jamais remis à zéro par le programme : effacer après avoir lu perdrait l'impulsion tombée entre les deux. La boucle prend la différence avec la lecture d'avant.</p>`,
    `<p>Les règles d'une routine à nous :</p><ul><li>Code en <code>IRAM_ATTR</code>, données en RAM interne, enregistrement avec <code>ESP_INTR_FLAG_IRAM</code>. Un seul appel vers la flash pendant une écriture est un plantage.</li><li>Ni <code>digitalRead()</code> ni <code>millis()</code> : ils sont en flash. Le registre des bornes et <code>esp_timer_get_time()</code> à la place.</li><li>Pas de <code>attachInterrupt()</code> : il enregistre le service sans IRAM, pour toutes les bornes à la fois.</li><li>Elle note et réveille. Elle ne décide rien, ne coupe rien, n'attend rien, sauf une section critique de quelques instructions.</li></ul>`,
    ["h", "pc", "Un passage de la boucle"],
    ["fig", "passnow"],
    ["h", "pc", "Qui écrit, qui lit, comment"],
    ["table", ["Quoi", "De → vers", "Comment"], [
      ["pc", "Fenêtres de pression", "i2c → boucle", "Anneau de 16 (320 ms) sous <code>portMUX</code>. Plein : la nouvelle est jetée et comptée. Rien depuis 40 ms : la boucle lit des fenêtres fausses, et le défaut vient à 120 ms"],
      ["pc", "État des contacts", "i2c → boucle", "Quelques octets sous <code>portMUX</code>"],
      ["pc", "Ordre au dimmer", "boucle ↔ i2c", "Une place, un numéro, un sémaphore binaire. La boucle attend 20 ms au plus"],
      ["pc", "Fronts de l'encodeur", "interruption → boucle", "Anneau de 256 fronts datés sous <code>portMUX</code>. Plein : rien de plus n'est noté, et la boucle l'apprend"],
      ["pc", "Poids et batterie", "scale → boucle", "Copie sous <code>portMUX</code>. Le plus récent seulement, sans file"],
      ["pc", "Tare", "boucle → scale", "Drapeau et heure atomiques, plus une notification. Jetée après 0,5 s ou si la balance est absente"],
      ["pc", "Ligne de console", "web → boucle", "Une place de 39 caractères. Trois états atomiques : vide, posée, en lecture. Reprise après 6 s par <code>compare_exchange</code> : la boucle l'a, ou ne l'aura jamais"],
      ["pc", "Texte de la console", "boucle → web", "Anneau de 512 Ko en PSRAM, sans verrou. La boucle écrit sans regarder ; le web copie, puis vérifie que rien n'a été recouvert"],
      ["pc", "Numéro et marque de chaque ligne du journal", "boucle → web", "Deux mots atomiques par ligne. Le web lit alors le fichier de la courbe lui-même"],
      ["pc", "Courbes à écrire", "boucle → boucle", "3 places de 17,8 Ko en PSRAM : une en cours, deux qui attendent. Toutes prises : la plus vieille est perdue, jamais la nouvelle"],
      ["pc", "État court (température, OFF)", "boucle → web", "Un mot atomique de 32 bits, remplacé deux fois par passage"],
      ["pc", "Droit d'écrire en flash", "boucle → réseau", "Un drapeau atomique, relu avant chaque morceau"],
      ["pc", "Changement de profil", "web → boucle", "Un drapeau à trois états : libre, posé, en cours. Repris après 5 s, sauf s'il est en cours"],
      ["pc", "Redémarrage voulu", "réseau → boucle", "Un drapeau atomique. La boucle choisit le moment"],
      ["pc", "Journal des événements", "tâches du réseau", "Un mutex. 90 événements en mémoire RTC : ils survivent à un redémarrage, pas à une coupure"],
    ]],
    `<p>Un <code>portMUX</code> masque les interruptions de son cœur et fait tourner l'autre en attente. On n'y met donc qu'une copie courte, jamais un échange sur un bus ni un accès à la flash.</p>`,
    ["p", "pc", "<b>La règle : le réseau ne fait jamais attendre la machine.</b> Il dépose, la boucle prend quand elle passe. Reste la flash, que les deux se partagent : une écriture en cours arrête les deux cœurs, et la boucle qui veut écrire attend que le réseau rende le système de fichiers ({S:flash})."],
  ]},
  {id: "split", title: "Contrôle et affichage : deux tâches", items: [
    `<p>Le principe est décidé (28 décembre) : le contrôle mesure, décide et commande ; l'affichage dessine et prend les gestes. Rien n'est partagé, tout est copié. D'abord une seule boucle sur la carte, les deux tâches en dernier.</p>`,
    ["p", "new", "Tout ce qui suit est une proposition. Un seul morceau est écrit : le verrou du bus SPI, plus bas."],
    ["fig", "taskssplit"],
    ["table", ["Tâche", "Cœur", "Priorité", "Ce qui la réveille", "Pile", "Chien de garde", "Ce qu'elle peut attendre"], [
      ["new", "Contrôle", "1", "10", "<code>vTaskDelayUntil()</code>, 5 ms", "12 Ko", "Oui, 6 s, et la tâche i2c à 1 s {D:hangcontrol}", "Le dimmer : 20 ms au plus, 3 normalement. La flash, au repos. Jamais le bus SPI ni l'affichage"],
      ["new", "Affichage", "1", "1", "Rien : c'est la boucle actuelle", "16 Ko, celle de la boucle", "Pas de redémarrage immédiat {D:hangdisplay}", "Le bus SPI, sans limite. En pratique rien : le contrôle le garde moins de 0,1 ms, sans dormir. Seul le diagnostic de la sonde, demandé par la ligne <code>p</code>, le garde plus : 1 ms environ, 10 essais d'une milliseconde au plus"],
      ["new", "Vidage de la console vers l'USB", "0", "à fixer", "à fixer", "à fixer", "Non", "Le PC qui lit"],
    ]],
    `<p>i2c (20), contrôle (10), affichage (1) : sur le même cœur, chacun interrompt le suivant à n'importe quel endroit. Un dessin de 30 ms ne coûte donc rien au contrôle, sauf s'il tient quelque chose dont le contrôle a besoin. Il n'y a qu'une chose de ce genre : le bus SPI.</p>`,
    ["fig", "splittime"],
    `<p class="mut">1 : mesure et régulation. 2 : aussi la photo de l'état. 3 : l'appui est pris, l'action part.</p>`,
    ["table", ["Sujet", "Contrôle", "Affichage"], [
      ["new", "Place {D:tasks}", "Cœur 1, priorité 10, toutes les 5 ms, pile 12 Ko", "Cœur 1, priorité 1 : la boucle Arduino actuelle"],
      ["new", "Contacts {D:contacts}", "Marche, ON/OFF, vapeur", "Sélection, encodeur"],
      ["new", "Mesures", "Pression, débit, sonde, niveau, poids", "Aucune"],
      ["new", "Sorties", "SSR, dimmer", "Écran, éclairage"],
      ["new", "Console {D:consoletask}", "Lit et répond, en mémoire", "Aucune"],
      ["new", "Flash {D:writer}", "Écrit, au repos", "Aucune"],
      ["new", "Bloqué {D:hangcontrol} {D:hangdisplay}", "Relais coupés après 1 s, puis redémarrage", "Le café finit, puis redémarrage au repos"],
    ]],
    ["h", "new", "Du contrôle vers l'affichage : la photo"],
    `<p>Le contrôle garde son état pour lui. Toutes les 20 ms il en publie une copie, courbes comprises. L'affichage prend une copie de cette copie avant de dessiner. {D:snapshot}</p>`,
    `<p>La taille, avec le code d'aujourd'hui : 176 octets de valeurs, plus deux courbes (le café en cours, un ancien) de 180 points sur deux octets. Soit environ 900 octets, quelques microsecondes par calcul. C'est assez court pour une section critique (<code>portMUX</code>) : personne n'attend plus longtemps que la copie.</p>`,
    ["code", "new", "Publier, puis prendre", `// contrôle, toutes les 20 ms
portENTER_CRITICAL(&verrou);  photo = etat;  photo.points = points;  portEXIT_CRITICAL(&verrou);

// affichage, avant chaque image
portENTER_CRITICAL(&verrou);  copie = photo;  portEXIT_CRITICAL(&verrou);
dessine(copie);                                // longtemps, sans aucun verrou`],
    `<p>Aujourd'hui les deux courbes de la photo sont des pointeurs vers les données du contrôle. C'est un point à changer. La liste des profils en est un autre : l'affichage y lit les noms, et le contrôle la remplace quand la page envoie un profil. {D:profilelist}</p>`,
    ["h", "new", "De l'affichage vers le contrôle : la file"],
    `<p>Une seule file, 16 places, dans l'ordre des gestes. Chaque demande porte son heure. {D:queue}</p>`,
    `<p>C'est une file de FreeRTOS : <code>xQueueSend()</code> copie la demande, elle ne garde pas de pointeur. L'affichage dépose avec un délai de 0 : pleine, elle refuse aussitôt, et le geste est compté comme perdu. Le brouillon voyage entier : les réglages font 236 octets, donc 16 places prennent environ 4 Ko de RAM interne.</p>`,
    ["h", "new", "L'ordre d'un tour du contrôle"],
    `<ol><li>Vider la file des demandes, brouillon compris.</li><li>Lire marche, ON/OFF et vapeur, puis poids et lignes du réseau.</li><li>Lire l'heure, <b>après</b> tout cela : une demande ne doit jamais être plus jeune que le tour qui la traite.</li><li>Pression et sécurités, débit, étapes du café.</li><li>Dimmer.</li><li>Sonde si son tour est venu et si le bus SPI est libre. Chauffe.</li><li>Écriture en flash si tout est au repos.</li><li>Publier la photo, répondre à la console, dormir jusqu'au tour suivant.</li></ol>`,
    ["code", "new", "Le corps de la tâche de contrôle", `reveil = xTaskGetTickCount()
pour toujours :
    tant que xQueueReceive(demandes, &d, 0) : traite(d)      // délai 0 : ne dort pas ici
    contacts ; poids ; lignes du réseau
    maintenant = millis()                                    // après les demandes
    pression, sécurités, débit, étapes, dimmer
    essaieLaSonde(maintenant) ; chauffe(maintenant)          // coupe après 1 s sans lecture
    au repos : une écriture en flash au plus
    toutes les 20 ms : publie la photo
    signe de vie pour la tâche i2c ; esp_task_wdt_reset()
    vTaskDelayUntil(&reveil, 5 ms)`],
    ["h", "new", "Marche pendant un réglage"],
    ["fig", "pushedit"],
    `<p>Le poids saisi pour CAL suit le même chemin. L'ordre d'aujourd'hui est gardé : poids de CAL, réglages, départ. {D:pushedit}</p>`,
    ["h", "pc", "Le bus SPI"],
    `<p>L'écran et la sonde partagent trois fils. L'affichage dessine par bandes d'une dizaine de lignes, environ 2 ms à 20 MHz. Entre deux bandes, si la sonde attend, il rend le bus. Le contrôle essaie de le prendre avec un délai de 0. Occupé : la sonde sera lue au tour suivant, 5 ms après.</p>`,
    ["p", "pc", "C'est écrit, et déjà en service dans la boucle unique. Les essais y réussissent toujours, puisqu'un dessin est fini quand la sonde est lue. La séparation des tâches n'aura rien à changer ici."],
    ["code", "pc", "Le mutex du bus, des deux côtés", `// contrôle : quand une lecture est due (250 ms)
si xSemaphoreTake(busSpi, 0) == pdTRUE :
    lit la sonde                                 // 4 octets à 1 MHz : environ 0,03 ms
    xSemaphoreGive(busSpi) ; sondeEnAttente = faux
sinon : sondeEnAttente = vrai                    // on n'attend pas : prochain tour, dans 5 ms

// affichage : entre deux bandes de 2 ms
si sondeEnAttente :                              // sinon il garde le bus et continue
    endWrite() ; xSemaphoreGive(busSpi)
    tant que sondeEnAttente, et 6 fois au plus : vTaskDelay(1)
    xSemaphoreTake(busSpi, portMAX_DELAY) ; startWrite()`],
    ["fig", "spitime"],
    `<p><b>Pourquoi le drapeau.</b> Le contrôle interrompt l'affichage en plein dessin, donc presque toujours avec le bus pris. Sans rien dire, il pourrait échouer à chaque tour d'une longue animation. La pause doit couvrir un tour entier du contrôle : un seul tic de 1 ms ne suffirait pas, le bus serait repris avant son retour.</p>`,
    `<p><b>Ce que cela garantit.</b> Un essai raté au plus, puis la sonde est lue : 261 ms au plus entre deux lectures. Il faut pour cela que rien ne retienne le contrôle avant l'essai. Un tour qui attend le dimmer arrive plus tard et peut coûter deux essais de plus. Avec trois tours de ce genre : 294 ms. On reste loin de la seconde qui coupe la chauffe. C'est calculé, et vérifié au PC avec les vrais dessins, enchaînés sans pause. Sans le drapeau, le même essai dépasse la seconde.</p>`,
    `<p><b>Pourquoi un verrou à nous.</b> La bibliothèque SPI d'Arduino a déjà les siens : <code>beginTransaction()</code> prend un mutex, puis un second dans la couche du dessous, tous deux avec <code>portMAX_DELAY</code>. Elle n'a pas de version « essaie ». Si le contrôle l'appelait pendant que l'affichage tient le bus, il attendrait sans limite. Donc <b>tout accès passe par notre mutex d'abord</b>, écran, sonde et diagnostic de la sonde compris. Quand on l'a, celui de la bibliothèque est toujours libre. Vérifié dans le socle installé (2.0.17).</p>`,
    ["table", ["Autre moyen", "Pourquoi pas"], [
      ["pc", "Sémaphore binaire", "Il n'a pas de propriétaire : n'importe qui peut le rendre, et une erreur passe inaperçue. Il n'a pas non plus l'héritage de priorité"],
      ["pc", "Section critique", "Interruptions masquées pendant 2 ms : le top de 2,5 ms et les fronts de l'encodeur arriveraient en retard"],
      ["pc", "Le verrou de la bibliothèque seul", "Il attend sans limite"],
    ]],
    `<p>Avec un délai de 0, l'héritage de priorité ne joue pas : le contrôle n'attend jamais, il n'y a donc rien à hériter. Il reste une protection si quelqu'un écrit un jour une attente à cet endroit.</p>`,
    `<p><b>Pas de DMA.</b> La bibliothèque remplit un tampon matériel de 64 octets et attend qu'il parte. Le processeur est donc occupé pendant tout le dessin. Ce n'est pas gênant : l'affichage est la tâche la moins prioritaire, et l'horloge du bus s'arrête simplement quand on l'interrompt.</p>`,
    `<p><b>Si l'affichage se bloque en tenant le bus.</b> Le contrôle échoue à chaque essai, sans jamais attendre. Au bout de 1 s sans lecture la chauffe est coupée ({S:securites}). La pompe, la pression et le bouton marche continuent. {D:hangdisplay}</p>`,
    `<p><b>Les bandes sont coupées à un seul endroit</b>, <code>Screen.h</code>. Les fichiers qui dessinent n'en savent rien. Une fenêtre de l'écran est toujours remplie jusqu'à son dernier pixel avant de rendre le bus. Sur la R4, rien de tout cela n'est compilé.</p>`,
    `<p>Les transactions ne s'emboîtent pas : le mutex n'est pas récursif, une tâche qui en ouvre deux se bloque elle-même.</p>`,
    `<p>La ligne <code>p</code> de la console teste la sonde, donc prend le bus. Pendant un dessin, elle répondra « redemander » au lieu d'attendre.</p>`,
    ["h", "new", "Ce que la boucle perd"],
    `<p>Ces mécanismes existent parce que la R4 a une boucle, 32 Ko de RAM et un écran lent. Proposition : les retirer un par un, chacun avec une mesure. {D:r4tricks}</p>`,
    ["table", ["Aujourd'hui", "Pourquoi", "Après"], [
      ["new", "Journal et dessin un passage sur deux", "Ne pas additionner deux travaux longs", "Retiré : deux tâches"],
      ["new", "Dessin coupé en morceaux (anneau seul, graphe par parties)", "Un passage court", "Retiré : le contrôle interrompt le dessin"],
      ["new", "Effacer seulement le disque visible", "Écran lent", "Retiré, déjà décidé le 27 décembre"],
      ["new", "Flash qui attend la fin d'une animation", "Un saut visible", "Gardé : l'affichage dit « j'anime » dans la file"],
      ["new", "Lecture d'un ancien café en étapes", "Flash lente", "Retiré : les zones sont en RAM"],
      ["new", "Budget d'attente de la console", "Port USB qui bloque", "Retiré : la console écrit en mémoire"],
      ["new", "Mesures de temps par passage", "Surveiller la limite de 50 ms", "Gardées, une par tâche"],
      ["new", "Ne pas écrire pendant un café", "La R4 se bloquait aussi", "Gardé : encore plus vrai ici"],
    ]],
    ["h", "new", "Et ensuite : l'image en mémoire"],
    `<p>Dessiner l'image entière en PSRAM (115 Ko), puis n'envoyer que les bandes qui changent. Plus de scintillement à éviter, donc beaucoup de code en moins. {D:image}</p>`,
  ]},
  {id: "regulation", title: "Les régulations", items: [
    ["fig", "loops"],
    ["table", ["Boucle", "Mesure", "Calcul", "Action"], [
      ["run", "Pression", "Fenêtre de 20 ms, filtre de Kalman", "Toutes les 50 ms : anticipation 6 %/bar, plus correction", "Niveau du dimmer, au plus toutes les 200 ms, plancher 42 %"],
      ["run", "Débit", "Impulsions sur 1 s", "Limite de débit, 5 % par ml/s", "Plafonne le même niveau"],
      ["run", "Volume ou poids", "Impulsions à chaque passage, ou poids 10 fois par seconde", "Volume prévu à l'arrêt, avec le retard appris", "Coupe la pompe, puis la vanne"],
      ["run", "Chaudière", "Sonde toutes les 250 ms, filtre 2 s", "LQG toutes les 250 ms", "SSR, par fenêtres de 1 s"],
    ]],
    `<p>Plus de poids depuis 0,6 s : la balance est tenue pour absente et l'estimation des débitmètres prend la suite. Au bout de 10 s elle garde la main jusqu'à la fin du café.</p>`,
    ["p", "pc", "Sur l'ESP32, seules les sources changent : la pression vient de l'ADS1115, les impulsions de compteurs matériels, le poids directement du Bluetooth. Les réglages des régulateurs ne bougent pas. Le zéro de pression est à refaire (<code>c zero</code>), car le convertisseur est un autre."],
    ["p", "new", "Avec deux tâches, ces boucles vivent toutes dans le contrôle, aux mêmes périodes."],
  ]},
  {id: "flash", title: "La mémoire flash", items: [
    ["fig", "flash"],
    ["h", "pc", "Ce qui est écrit, et quand"],
    ["table", ["Donnée", "Où", "Quand"], [
      ["pc", "Réglages", "machine (NVS)", "1,5 s après le dernier changement, ou juste avant un café"],
      ["pc", "Valeurs apprises", "machine (NVS)", "Après un café"],
      ["pc", "Causes des 8 derniers démarrages", "machine (NVS)", "30 s après le démarrage"],
      ["pc", "Journal, 50 lignes", "<code>/journal.bin</code>", "Après un café"],
      ["pc", "Courbes, une par ligne du journal", "<code>/curve_0.bin</code> à <code>/curve_49.bin</code>", "Après un café, la plus récente à la place de la plus ancienne"],
      ["pc", "Profils, 12 places", "<code>/profile_0.json</code> à <code>/profile_11.json</code>", "Quand la page en envoie un"],
      ["pc", "À qui est chaque place de profil", "machine (NVS)", "Quand un profil change"],
      ["pc", "App du téléphone", "<code>/app.apk</code>", "Quand on l'envoie"],
      ["pc", "Clés de la balance, Wi-Fi", "nvs", "Quand ils changent, au repos"],
    ]],
    ["h", "pc", "La courbe d'un café"],
    `<p>Une seule courbe par café, en entier, dans son fichier. Chaque mesure y a sa propre période, écrite dans le fichier : on peut donc en changer plus tard, les anciens fichiers restent lisibles. Il contient aussi la date du départ, prise sur internet par la tâche réseau. Sans réseau, le café n'a pas de date, rien d'autre ne change.</p>`,
    ["table", ["Mesure", "Période", "Pas"], [
      ["pc", "Pression", "50 ms", "0,01 bar"],
      ["pc", "Commande de la pompe", "50 ms", "1 %"],
      ["pc", "Eau In et Out depuis le début", "100 ms", "0,025 ml, moins qu'une impulsion"],
      ["pc", "Poids", "100 ms", "0,1 g"],
      ["pc", "Consigne de pression", "100 ms", "0,1 bar"],
      ["pc", "Température", "500 ms", "0,01 °C"],
      ["pc", "Puissance de chauffe", "500 ms", "1 %"],
    ]],
    `<p>Un café de 90 s prend 12,3 Ko, le plus long (130 s) 17,8 Ko. Les 50 plus longs, 0,9 Mo. L'app du téléphone en prend 0,14 (2,8 avant le 29 décembre), et 1,4 Mo lui sont toujours refusés : c'est la place du journal, des courbes et des profils, même quand ils ne sont pas encore écrits.</p>`,
    `<p>L'écran dessine les mêmes points qu'avec la R4, un toutes les 500 ms. La page du journal montre tous les points.</p>`,
    ["h", "pc", "Les coupures de courant"],
    `<p>Dans LittleFS, chaque zone est un fichier avec une somme de contrôle. On écrit à côté, on relit, puis on renomme. Dans NVS, la nouvelle valeur s'ajoute avant que l'ancienne soit effacée. Une coupure laisse l'ancien ou le nouveau, jamais un mélange. Une zone abîmée est ignorée, les autres restent.</p>`,
    `<p>Si LittleFS refuse de s'ouvrir trois fois de suite, il est formaté : journal et profils perdus, réglages gardés (accepté le 28 décembre).</p>`,
    ["h", "pc", "Le verrou d'écriture"],
    ["fig", "write"],
    `<p>Ce qui se passe, lu dans le socle installé (ESP-IDF 4.4) :</p>`,
    ["code", "pc", "Une écriture en flash, vue du système", `prend le mutex de la flash                      // portMAX_DELAY : un seul à la fois, tous cœurs
sa tâche monte en priorité 24, la plus haute
esp_ipc_call(autre cœur) : une tâche de priorité 24 y tourne en boucle, en RAM
sur les deux cœurs : ordonnanceur suspendu, interruptions hors IRAM masquées
cache coupé                                     // plus de code en flash, plus de PSRAM
    efface un secteur de 4 Ko, ou écrit         // la durée à mesurer
cache rendu, interruptions et tâches reprennent // avant le bloc suivant`],
    `<p>La priorité n'y change donc rien : la tâche i2c (20) s'arrête aussi, même si c'est le serveur web (1) qui écrit.</p>`,
    ["table", ["Pendant un arrêt de 50 ms, par exemple", "Effet"], [
      ["pc", "Relais et dimmer", "Gardent leur état. Personne ne régule ni ne surveille la pression"],
      ["pc", "Pression", "20 lectures perdues. Le défaut vient à 100 ms de fenêtres mauvaises"],
      ["pc", "Débit", "Rien de perdu : compteur matériel"],
      ["pc", "Encodeur", "Rien de perdu jusqu'à 256 fronts, traités après"],
      ["pc", "Bouton marche", "Lu après l'arrêt : la pompe part en retard d'autant"],
      ["pc", "Chien de garde", "Pas nourri. Il a 6 s : sans effet"],
    ]],
    `<p>Lire un <b>fichier</b> coupe aussi le cache, mais très peu : environ 0,1 ms pour 4 Ko, par calcul. Le réseau peut donc lire une courbe pendant un café. Le programme et ses constantes passent par le cache et n'arrêtent rien.</p>`,
    `<p>LittleFS n'a qu'un mutex pour tout le système de fichiers, et il s'attend sans limite. Un verrou à nous passe donc devant (<code>FileLock</code>). Le réseau attend son tour et le rend après chaque opération. <b>La boucle essaie, et n'attend jamais.</b> Si les fichiers sont pris au moment d'un départ, la pompe part quand même : la ligne du journal reste en RAM et s'écrit après le café, avant les courbes.</p>`,
    `<p>L'ordre est toujours le même : notre verrou, le mutex de LittleFS, puis celui de la flash. Jamais dans une section critique. NVS a son propre mutex, que la boucle attend encore : le réseau n'y écrit qu'au repos, une valeur à la fois. À mesurer.</p>`,
    `<p>Un arrêt de la carte de 100 ms ressemblerait à un capteur de pression en panne. La règle est donc simple : <b>pas d'écriture pendant un café, un rinçage, un refroidissement ou un étalonnage</b>. Le réseau écrit par morceaux de 4 Ko au plus et relit le drapeau avant chacun. Un café lancé juste après cette lecture attend la fin de ce morceau, pas du suivant.</p>`,
    ["p", "pc", "<b>Un café lancé tout de suite après un autre</b> n'attend pas la courbe du précédent : elle reste en PSRAM et s'écrit après. Une coupure de courant entre-temps perd cette courbe, pas la ligne du journal. Les réglages et la ligne en attente, courts, sont encore écrits avant la pompe. Si le réseau tient les fichiers à cet instant, la ligne attend aussi la fin du café ; une coupure de courant pendant ce café la perd."],
    ["p", "new", "Une option de l'ESP32 permet d'exécuter le programme depuis la PSRAM pendant une écriture. Elle demande de recompiler le socle Arduino : {D:psram}."],
    ["h", "pc", "Reprendre les valeurs de la R4"],
    `<p><code>flash_backup.py save</code> lit la R4 par le pont, ou par le port USB de la R4 une fois le pont parti. <code>restore</code> écrit dans l'ESP32, par le Wi-Fi ou par l'USB, et relit. Les réglages et les valeurs apprises suivent. Le profil choisi et le zéro de pression sont à refaire. L'historique, c'est-à-dire le journal et ses courbes, ne suit pas : c'est décidé (29 décembre). Il reste lisible en texte sur le PC, et l'ESP32 commence avec un journal vide.</p>`,
    ["p", "pc", "<b>Sauvegarder l'ESP32.</b> <code>flash_backup.py save --esp32</code>, par le Wi-Fi ; par l'USB, les profils manquent. Une mise à jour normale garde d'elle-même réglages, profils et journal : ils sont dans des partitions à part. Une sauvegarde de temps en temps suffit, et une avant une mise à jour qui change le rangement des données. Elle sert si la carte meurt, si le système de fichiers devient illisible, ou à ce changement. <code>check.sh deploy esp32 usb</code> refuse d'écrire si le découpage de la mémoire change ; par le Wi-Fi, il n'est pas vérifié."],
  ]},
  {id: "vie", title: "La vie de la machine", items: [
    ["fig", "boot"],
    `<p>La première mise à 0 des relais est faite dans un constructeur C++, avant que le système lance ses tâches. <code>setup()</code> la refait borne par borne : le niveau d'abord, la direction ensuite, donc sans impulsion. La tâche i2c se met sous le chien de garde dès sa création ; la boucle ne s'y met qu'à la fin de <code>setup()</code>. Avant, un blocage ne redémarre pas la carte, mais les relais sont déjà coupés.</p>`,
    `<p>Les tâches du réseau sont créées plus tôt qu'elles ne travaillent : elles attendent, par pas de 100 ms, que la boucle ouvre le verrou d'écriture. La radio écrit en effet son étalonnage en flash à son premier démarrage.</p>`,
    ["fig", "onoff"],
    `<p>Le réseau peut aussi demander un redémarrage, après une mise à jour. Il n'a lieu que si rien ne tourne, sans défaut verrouillé ni goutte « pas d'eau » qui clignote, et 10 s après le dernier geste. {D:delays}</p>`,
    ["h", "run", "Veille"],
    `<p>Après 30 min sans geste la chauffe s'arrête, 10 min plus tard l'écran s'éteint. La vapeur oubliée s'arrête après 5 min.</p>`,
    ["fig", "states"], ["fig", "coffee"],
    ["h", "pc", "La fin du café"],
    `<p>Le résultat reste 30 s à l'écran. Les écritures passent une par une, une par passage de boucle. Un nouveau café peut partir avant la fin : les réglages et la ligne en attente sont alors écrits avant la pompe, la courbe après ce café.</p>`,
  ]},
  {id: "reseau", title: "Le réseau", items: [
    ["fig", "network"],
    ["table", ["Route", "Ce qu'elle fait", "Protection"], [
      ["pc", "<code>/</code>, <code>/journal</code>, <code>/curve</code>", "Page, cafés, fichier d'une courbe", "Aucune, lecture"],
      ["pc", "<code>/status</code>, <code>/state</code>, <code>/console</code>", "État, texte de la console", "Aucune, lecture"],
      ["pc", "<code>/log</code>, <code>/memory</code>", "Démarrages, événements, mémoire libre", "Aucune, lecture"],
      ["pc", "<code>/app.apk</code>", "L'app pour le téléphone", "Aucune, lecture"],
      ["pc", "<code>GET /profiles</code>", "Liste ou texte des profils", "Aucune, lecture"],
      ["pc", "<code>POST /command</code>, <code>/send</code>, <code>/tare</code>", "Ligne de console, tare", "En-tête <code>X-Coffee: 1</code>"],
      ["pc", "<code>POST /profiles</code>, <code>/profiles/remove</code>", "Envoyer, retirer un profil", "En-tête <code>X-Coffee: 1</code>"],
      ["pc", "<code>POST /update</code>, <code>/update/cancel</code>, <code>/app</code>", "Nouveau programme, nouvelle app", "Mot de passe (Digest)"],
    ]],
    `<p>Toutes les routes vérifient le nom demandé. L'en-tête empêche une autre page web ouverte dans le navigateur d'agir sur la machine. Il n'arrête pas quelqu'un déjà présent sur le réseau de la maison.</p>`,
    `<p>Une ligne qui peut faire couler de l'eau est refusée si le serveur est resté occupé pendant les 2 s d'avant : elle a pu attendre, et agirait trop tard. Un arrêt passe toujours. Les autres petits choix du réseau : {D:netsmall}.</p>`,
    ["h", "pc", "Balance et Wi-Fi"],
    `<ul><li>Une balance déjà connue revient même pendant un café. Une balance neuve s'appaire au repos : {D:pairing}.</li><li>Pas de recherche de Wi-Fi pendant un café : les deux partagent la même radio. Un Wi-Fi perdu revient après.</li><li>Seule la carte parle à la balance. L'app ne le fait plus.</li></ul>`,
    ["h", "pc", "Les profils"],
    `<p>9 places de café et 3 d'utilitaires. Un profil envoyé est vérifié, écrit à côté, puis pris par la boucle quand la machine est au repos depuis 2 s. Après 5 s sans repos, le changement est refusé et rien n'a bougé. Un profil retiré le reste. « Ascaso » se remplace mais ne se retire pas. Les autres règles : {D:profsmall}.</p>`,
    ["h", "pc", "Les mises à jour"],
    ["fig", "update"],
    ["code", "pc", "Les deux places et le choix", `esp_ota_get_next_update_partition()      // app0 tourne : app1, et l'inverse
esp_ota_begin(SEQUENTIAL)                // chaque secteur est effacé quand l'envoi y arrive, pas toute la place d'un coup
esp_ota_write() par morceau de 1,4 Ko    // le drapeau de la flash est relu avant chacun
esp_ota_end()                            // relit et vérifie l'empreinte ; le choix n'est pas encore écrit
... la boucle attend le repos ...
esp_ota_set_boot_partition()             // vérifie encore, puis écrit otadata
esp_restart()`],
    `<p><code>otadata</code> dit au chargeur de démarrage quelle place lancer. Au premier démarrage, le nouveau programme est « à confirmer ». Aujourd'hui le socle Arduino le confirme tout de suite, avant <code>setup()</code>. Un programme qui plante encore plus tôt est abandonné par le chargeur ; un programme qui plante après ne l'est plus.</p>`,
    `<p>Au redémarrage, les relais sont coupés en tout premier. La vérification du nouveau programme, qui est longue, vient après.</p>`,
    ["p", "new", "Pour un vrai retour automatique, il faut dire au socle d'attendre (<code>verifyRollbackLater()</code>), puis confirmer soi-même une fois le Wi-Fi joint (<code>esp_ota_mark_app_valid_cancel_rollback()</code>). Cette confirmation écrit en flash : au repos seulement. Tant qu'elle n'est pas faite, ESP-IDF refuse aussi toute nouvelle mise à jour."],
    ["p", "new", "Un programme qui démarre mais ne rejoint pas le Wi-Fi se remplace par le port USB. C'est accepté pour les premiers essais. Pour la suite : {D:rollback}."],
    ["h", "new", "Le nom sur le réseau"],
    `<p>La carte s'appelle <code>coffee-screen-esp32</code>. Le nom <code>coffee-screen</code> reste au pont, donc au NANO, tant qu'il est en service. L'app cherche <code>coffee-screen</code> et ne trouve donc pas la machine. {D:name}</p>`,
  ]},
  {id: "securites", title: "Les sécurités", items: [
    ["table", ["Défaut", "Café en cours", "Café suivant", "Chauffe", "Écran", "Ce qui l'efface"], [
      ["run", "Surpression : 12 bar pendant 100 ms", "Tout s'arrête", "Refusé", "Inchangée", "Goutte qui clignote", "ON/OFF"],
      ["run", "Capteur de pression perdu, ou muet depuis le démarrage", "Continue, à fond là où le profil règle la pression : l'OPV limite. Clean et Descale continuent sur le débit, pompe à 60 % au plus", "Flat et Adaptive refusés. Les autres partent : seule l'OPV limite alors la pression. Rinçage permis", "Inchangée", "« No sensor » sur un profil refusé", "Le retour du capteur"],
      ["run", "Sonde en défaut, une lecture suffit", "Va à sa fin", "Refusé. Rinçage et Clean permis", "Coupée", "« ERR » (rien si Clean est choisi)", "ON/OFF"],
      ["pc", "Sonde pas lue depuis plus de 1 s", "Continue", "Permis", "Coupée", "Rien, pas de « ERR »", "La lecture suivante, seule"],
      ["run", "Plus de 10 °C au-dessus de la consigne", "Continue", "Permis", "Coupée", "Température", "Le retour sous le seuil"],
      ["run", "Dimmer muet 3 s", "Pompe arrêtée", "S'arrête aussitôt", "Inchangée", "Le résultat, sans message", "Son retour"],
      ["pc", "Boutons perdus 0,5 s", "Pompe arrêtée", "Refusé", "Coupée", "« No button »", "Leur retour"],
      ["run", "Pas d'eau : moins de 2 ml en 5 s", "Pause, 5 min au plus. Manual, Time et Clean s'arrêtent", "Après un appui", "Inchangée", "Goutte qui clignote", "Bouton marche"],
      ["run", "Réservoir à 0 %", "Continue", "Refusé", "Inchangée", "Goutte qui clignote", "Le remplissage"],
      ["run", "Café de plus de 120 s", "S'arrête", "Permis", "Inchangée", "Le résultat, sans message", "Rien à faire"],
      ["run", "Clean sans filtre aveugle", "S'arrête", "Permis", "Inchangée", "« No basket »", "Un nouveau départ"],
      ["pc", "Boucle bloquée 6 s", "Relais coupés, redémarrage", "Permis", "Reprend", "Accueil", "Automatique"],
      ["pc", "Plantage du programme", "Relais coupés, redémarrage", "Permis", "Reprend", "Accueil", "Automatique"],
      ["pc", "Serveur web figé 60 s", "Continue", "Permis", "Inchangée", "Rien", "Redémarrage au repos"],
      ["pc", "Machine sur OFF", "S'arrête", "Refusé", "Coupée", "Noir", "ON"],
    ]],
    `<p class="mut">Le capteur de niveau n'est pas câblé sur la R4 : sa règle est dans le programme en service, mais elle n'a jamais joué.</p>`,
    ["p", "pc", "<b>Sonde muette ou sonde en défaut : deux choses.</b> En défaut, elle a donné une valeur fausse : on ne la croit plus avant ON/OFF. Muette, elle n'a pas été lue, par exemple parce que l'écran tenait le bus, ou sa puce a perdu sa configuration et répète sa dernière valeur (elle est alors reconfigurée) : la température affichée est vieille, donc on ne chauffe plus, et tout revient avec la lecture suivante. Avec une seule boucle ce cas est rare. Il comptera avec les deux tâches ({S:split})."],
    ["h", "pc", "Les chiens de garde"],
    ["table", ["Gardien", "Ce qu'il surveille", "Délai", "Ce qu'il fait"], [
      ["pc", "Chien de garde des tâches", "La boucle et la tâche i2c. Chacune doit le nourrir elle-même", "6 s", "Plantage voulu : relais coupés, trace, redémarrage"],
      ["pc", "Chien de garde des interruptions (celui du socle)", "Les interruptions de chaque cœur, masquées trop longtemps", "0,3 s", "Le même plantage"],
      ["pc", "<code>webwatch</code>", "Le serveur web", "60 s", "Demande un redémarrage, au repos"],
      ["pc", "Âge des données", "Pression 120 ms, contacts 0,5 s, sonde 1 s, dimmer 3 s", "—", "Le défaut de chacun, sans redémarrer"],
      ["pc", "Chute de tension (celui du socle)", "Le 3,3 V, seuil le plus bas de la puce", "—", "Remise à zéro par le matériel, sans passer par le programme. Les bornes flottent, les résistances coupent les relais"],
    ]],
    `<p>Par défaut le système surveille aussi la tâche de repos du cœur 0, à 5 s. Nous l'enlevons : un serveur web qui tourne en rond aurait redémarré la carte au milieu d'un café. Le délai de 6 s vient des 5,6 s de la R4, arrondies : il se compte en secondes entières.</p>`,
    ["p", "pc", "Une boucle bloquée laisse donc la pompe et la chauffe dans leur état pendant 6 s au plus."],
    ["code", "pc", "Couper les relais, quoi qu'il arrive", `IRAM_ATTR relaisCoupes() :
    GPIO_OUT_W1TC = pompe | chauffe | vanne     // un registre, une écriture : ni flash, ni pilote, ni verrou

__wrap_esp_panic_handler(info) :                // -Wl,--wrap=esp_panic_handler
    relaisCoupes()                              // avant la trace, qui prend du temps
    __real_esp_panic_handler(info)

__wrap_esp_restart() :                          // -Wl,--wrap=esp_restart : ce n'est pas un plantage
    relaisCoupes()
    GPIO_ENABLE_W1TC = pompe | chauffe | vanne  // plus des sorties : une tâche qui tourne encore ne peut pas les rallumer
    __real_esp_restart()                        // les routines de sortie, puis le redémarrage
constructeur C++ : relaisCoupes()               // au redémarrage, avant setup()`],
    `<p>Il le faut parce qu'un plantage ne redémarre que les deux cœurs : les bornes gardent leur niveau pendant la trace, le chargeur et le début du programme. Tout plantage passe par là : chien de garde, <code>abort()</code>, accès mémoire interdit, pile débordée. L'essai <code>xiao_s3_crash</code> doit le prouver sur des LED.</p>`,
    ["p", "new", "Avec deux tâches on peut faire mieux : {D:hangcontrol}. Un piège à éviter : compter les passages de la tâche i2c, pas les tops de la minuterie, qui continuent pendant une écriture en flash."],
    ["code", "new", "La tâche i2c surveille le contrôle", `// à chaque passage de la tâche i2c
si signeDeVie a changé : muet = 0
sinon si ++muet >= 400 :                        // 400 passages de 2,5 ms = 1 s
    relaisCoupes() ; coupeParGarde = vrai       // le contrôle le lit s'il revient : café en erreur`],
    `<p><b>Ce qu'aucun programme ne remplace.</b> Un SSR en panne reste souvent fermé : la chauffe est alors bloquée en marche et le programme n'y peut rien. Il faut un fusible thermique indépendant sur la chaudière. À vérifier de ses yeux avant de remettre le 230 V. Pour la pression, l'OPV joue ce rôle.</p>`,
  ]},
  {id: "essais", title: "Essais et mise en route", items: [
    ["table", ["Où", "Ce que ça prouve", "Ce que ça ne prouve pas"], [
      ["pc", "Tests au PC, <code>machine/test/run.sh</code> : une centaine de fichiers", "La logique, les coupures d'écriture, les files, les refus", "Les durées, les puces, la radio"],
      ["run", "Simulateur : 33 essais, avec le vrai écran dessiné", "Interface et séquence du café", "Rien du code propre à l'ESP32 : il ne le contient pas"],
      ["pc", "Compilation, <code>tools/check.sh</code> et GitHub", "Que le programme tient et se compile", "Qu'il démarre"],
      ["pc", "Programme d'essai de la carte et plan au multimètre", "Les soudures et les bornes", "La machine complète"],
    ]],
    `<p>Le programme d'essai et son plan sont dans l'autre dépôt (<code>esp32_coffee_screen</code>). Ils sont écrits, mais les essais restent à faire : ce programme n'a pas tourné non plus.</p>`,
    ["h", "new", "Ce que seule la carte dira"],
    `<ul><li>Durée réelle et régularité du créneau de 2,5 ms.</li><li>Durée la plus longue d'une écriture en flash, et ce que l'encodeur perd pendant.</li><li>Temps entre l'appui et la pompe : environ 35 ms au plus par le calcul, dont 30 d'anti-rebond. Un dessin en cours ou une écriture qui attend s'y ajoute.</li><li>Balance et Wi-Fi ensemble pendant un café.</li><li>Piles et mémoire libres après quelques jours.</li><li>Trente coupures de courant pendant des écritures.</li><li>Relais coupés pendant tout un redémarrage et après un plantage.</li><li>Écran à 40 MHz sur les vrais fils.</li><li>Dimmer après une coupure du secteur.</li></ul>`,
    ["h", "new", "L'ordre de mise en route"],
    ["fig", "plan"],
    `<ol><li><b>Avant tout : prendre la carte du pont.</b> Journal du pont lu, R4 sauvegardée, mémoire du pont copiée sur le PC. Puis la puce est effacée. L'ancienne carte du pont, le NANO, prend sa place auprès de la R4. Sa radio est plus faible d'environ 28 dB : si elle ne suffit pas, la balance, la page, l'app et la mise à jour de la R4 par le Wi-Fi s'arrêtent ce jour-là.</li><li><b>Établi, sans 230 V.</b> Tensions, bus, bornes, écran. Les SSR commandent des LED. {D:order}</li><li><b>Plantage provoqué</b>, par un programme d'essai à part (<code>xiao_s3_crash</code>). Les LED doivent s'éteindre.</li><li><b>Dans la machine.</b> Valeurs de la R4 reprises, <code>c zero</code>, eau froide, puis chauffe.</li><li><b>Premiers cafés.</b> Une seule boucle.</li><li><b>Deux tâches.</b></li><li><b>Image en mémoire</b>, un essai.</li></ol>`,
    `<p>La liste à cocher, étape par étape, avec les commandes et les valeurs attendues : <a href="mise_en_route_esp32_fr.html">mise_en_route_esp32_fr.html</a>.</p>`,
    ["h", "new", "Le retour à la R4"],
    `<p>Remettre la R4 rend une machine qui fait le café seule, sans balance ni Wi-Fi. Pour retrouver aussi le pont, le NANO se rebranche sur la R4. La copie du XIAO peut aussi se remettre sur sa carte (<code>esp32_deploy.py putback</code>), mais le XIAO reste soudé sur la porteuse et ce montage n'a jamais été essayé. Les cafés faits sur l'ESP32 n'y seront pas. Combien de temps garder cette porte ouverte : {D:wayback}.</p>`,
  ]},
  {id: "decisions", title: "Décisions à discuter", items: [
    `<p>Chaque point a une proposition, déjà dessinée dans la page. {pc} veut dire que la proposition est déjà écrite dans le code. La changer reste possible.</p>`,
    ["decisions"],
  ]},
  {id: "decide", title: "Déjà décidé", items: [
    `<p>Pour mémoire. Rien à refaire ici, sauf changement d'avis.</p>`,
    ["list", ["Date", "Décision"], [
      ["24 décembre", "La carte reste alimentée, machine éteinte. Confirmé le 28."],
      ["24 décembre", "ON/OFF efface les défauts, par un redémarrage."],
      ["24 décembre", "Pression moyennée sur 20 ms."],
      ["24 décembre", "Ordre sur le bus I2C : pression, dimmer, boutons. À revoir sur la carte."],
      ["24 décembre", "Aucun envoi de programme pendant une extraction."],
      ["24 décembre", "Actions du réseau : en-tête <code>X-Coffee</code>, sans mot de passe."],
      ["24 décembre", "Profils en JSON, gardés sur la machine."],
      ["27 décembre", "Effacer tout l'écran, pas seulement le disque visible."],
      ["28 décembre", "Contrôle et affichage en deux tâches, avec copies, une file, un verrou SPI. Une seule boucle d'abord."],
      ["28 décembre", "Bouton marche lu par le contrôle."],
      ["28 décembre", "Boutons perdus : pompe et chauffe coupées."],
      ["28 décembre", "Pression perdue : le café en cours continue. Pour les suivants, voir le 2 janvier."],
      ["28 décembre", "Sonde en défaut : le café va à sa fin, aucun autre ne part."],
      ["28 décembre", "Chauffe coupée après 1 s sans lecture de la sonde. Elle revient seule."],
      ["28 décembre", "Attendre quelques semaines de journal du pont avant de choisir : aucun plantage venu tout seul, tout sur l'ESP32 ; sinon, le pont reste d'abord. Avec un seul XIAO, « reste d'abord » veut dire attendre, ou garder le NANO comme pont ({D:onechip})."],
      ["28 décembre", "NVS pour les réglages, LittleFS pour le reste. Partition <code>machine</code> à part."],
      ["28 décembre", "Causes des démarrages gardées après une coupure."],
      ["28 décembre", "Valeurs de la R4 reprises, sauf le zéro de pression."],
      ["28 décembre", "9 places de profils. Une place libérée peut resservir."],
      ["28 décembre", "Une ligne du réseau qui peut faire couler de l'eau est refusée si le serveur est resté occupé pendant les 2 s d'avant. Un arrêt passe toujours."],
      ["28 décembre", "Wi-Fi perdu pendant un café : il revient après."],
      ["28 décembre", "LittleFS formaté après 3 échecs. Journal et profils perdus, réglages gardés."],
      ["28 décembre", "Pas de redémarrage par le réseau quand la goutte « pas d'eau » clignote."],
      ["28 décembre", "Routes des profils sans mot de passe. Un profil retiré le reste. « Ascaso » se remplace, ne se retire pas."],
      ["28 décembre", "Nom <code>coffee-screen-esp32</code> tant que le pont est en service. La suite : {D:name}."],
      ["28 décembre", "Mise à jour qui rate le Wi-Fi : reprise par USB, pour les premiers essais."],
      ["28 décembre", "La balance n'est tenue que par la carte, jamais par l'app."],
      ["29 décembre", "Historique de la R4 (journal et courbes) non repris sur l'ESP32. Les réglages et les valeurs apprises le sont."],
      ["29 décembre", "Une seule courbe par café, sans courbe rapide à part. 50 cafés, 50 courbes, un fichier chacune, avec la date du café."],
      ["29 décembre", "Au départ d'un café, la courbe d'avant attend en PSRAM et s'écrit après. Une coupure la perd, elle seule."],
      ["29 décembre", "Écran à 20 MHz au premier démarrage. 40 MHz essayé ensuite, quand l'image est propre."],
      ["29 décembre", "Pas de sauvegarde avant chaque mise à jour : elle garde tout d'elle-même. Une de temps en temps, et une avant un changement de rangement des données."],
      ["29 décembre", "Le XIAO du pont devient l'ESP32 de la machine. Il n'y a pas de deuxième XIAO ; l'ancienne carte du pont, le NANO, le remplace sans doute un temps."],
      ["29 décembre", "Sonde qui trouve le bus SPI occupé : un drapeau « sonde en attente ». L'affichage le voit entre deux bandes et laisse le bus libre jusqu'à la lecture, 6 ms au plus. Écrit le même jour."],
      ["29 décembre", "Plantage et blocage provoqués par un programme d'essai à part, jamais dans celui de la machine."],
      ["2 janvier", "Sans pression fiable, capteur perdu ou muet depuis le démarrage : seuls les profils qui en ont besoin sont refusés. La surpression n'est alors plus vue, seule l'OPV limite."],
    ]],
  ]},
];

// In the order of the moments: power, coffee, later. state "pc": what is proposed is what the code does already.
// n: its number on the page (D2...), given once: it is quoted elsewhere, so the one of a decision that is taken is not used again
const DECISIONS = [
  {n: 2, id: "order", when: "power", state: "new", ask: "L'ordre de mise en route proposé convient-il ?", take: "Établi sans 230 V, plantage provoqué sur des LED, eau froide, chauffe, café.", why: "Le plus dangereux, un relais qui reste fermé, est vérifié avant que le 230 V soit branché.", other: "Monter directement dans la machine. Plus vite fait, mais la coupure des relais ne serait jamais prouvée à vide."},
  {n: 3, id: "onechip", when: "coffee", state: "pc", ask: "Le réseau va-t-il sur la même carte dès le premier café ?", take: "Oui, il n'y a qu'un XIAO. La règle du 28 décembre décide donc du moment où prendre la carte du pont : quand son journal, après quelques semaines, ne montre aucun plantage venu tout seul. Il faut le lire avant, il disparaît avec le pont.", why: "Le code est écrit ainsi. Un plantage du réseau couperait un café, il faut donc savoir s'il arrive.", other: "Garder un pont à côté au début, sur le NANO. Un plantage du réseau épargne le café, mais il faut adapter la liaison USB et la mise à jour du pont : un travail jeté ensuite."},
  {n: 4, id: "pairing", when: "coffee", state: "pc", ask: "Une balance neuve ne s'appaire-t-elle qu'au repos ?", take: "Oui. Une balance déjà connue revient à tout moment.", why: "L'appairage écrit ses clés en flash, ce qui arrête les deux cœurs.", other: "Appairer aussi pendant un café, et garder les clés en mémoire jusqu'à la fin. Du code en plus pour un cas qui arrive une fois."},
  {n: 5, id: "delays", when: "coffee", state: "pc", ask: "Les délais choisis pendant le codage conviennent-ils ?", take: "OFF pris après 100 ms. Écritures finies en 5 s avant de redémarrer. Redémarrage demandé par le réseau après 10 s sans geste, même machine éteinte. Changement de profil après 2 s de repos, refusé après 5 s. Serveur jugé figé après 60 s. Tare jetée après 0,5 s.", why: "Assez longs pour ignorer un parasite, assez courts pour ne pas se remarquer.", other: "Les ajuster à l'usage. Ce sont des constantes, sans autre coût qu'une mise à jour."},
  {n: 6, id: "netsmall", when: "coffee", state: "pc", ask: "Les petits choix du réseau conviennent-ils ?", take: "La tare est refusée aussi quand le serveur était occupé. Une ligne USB à moitié tapée bloque celle du réseau 5 s au plus. Une réponse dure 60 s au plus. Une mise à jour n'entre que par la page web ou <code>check.sh</code>, pas par l'outil réseau d'Arduino. Un programme n'est pris que s'il porte le nom de cette carte.", why: "Rien ne doit agir en retard. Et le pont a la même puce : son programme serait accepté par erreur.", other: "Lever l'un ou l'autre de ces refus. Peu de code, mais des surprises possibles."},
  {n: 7, id: "profsmall", when: "coffee", state: "pc", ask: "Les petits choix des profils conviennent-ils ?", take: "Un fichier abîmé garde sa place et ses réglages. « Clean » choisi compte comme machine occupée. CAL n'est plus proposé après un changement de profils. Un profil d'origine retiré ne revient qu'en renvoyant son JSON. « Manual » et « Time » gardent une seule phase. Une coupure pendant un remplacement peut laisser l'ancien profil avec ses réglages par défaut.", why: "Un profil ne doit jamais hériter des réglages d'un autre.", other: "Un bouton « profils d'origine » dans la page. Pratique, mais du code en plus."},
  {n: 10, id: "wayback", when: "coffee", state: "new", ask: "Combien de temps garder la R4 prête à remonter ?", take: "Jusqu'à une cinquantaine de cafés sans défaut sur l'ESP32. Ensuite seulement, retirer le code de la R4. Garder aussi la copie du pont sur le PC.", why: "Le même code sert les deux cartes : garder la R4 coûte peu. Mais le retour est partiel : la R4 seule fait le café sans balance ni Wi-Fi. Avec le NANO comme pont, on retrouve les deux, si sa radio suffit.", other: "Retirer la R4 dès les premiers cafés. Code plus simple tout de suite, mais plus de retour rapide."},
  {n: 11, id: "tasks", when: "later", state: "new", ask: "Où placer les deux tâches ?", take: "Les deux sur le cœur 1. Contrôle en priorité 10 toutes les 5 ms, affichage en priorité 1.", why: "Le contrôle interrompt le dessin quand il veut. Le réseau reste seul sur le cœur 0.", other: "L'affichage sur le cœur 0, avec le réseau. Plus de calcul disponible, mais un dessin gêné par le Wi-Fi."},
  {n: 12, id: "contacts", when: "later", state: "new", ask: "Quels contacts le contrôle lit-il lui-même ?", take: "Marche, ON/OFF et vapeur. Sélection et encodeur restent à l'affichage.", why: "Les trois premiers commandent la machine. Le sens des deux autres dépend de l'écran affiché.", other: "Tout au contrôle. Une seule règle, mais il devrait connaître les écrans."},
  {n: 13, id: "consoletask", when: "later", state: "new", ask: "Dans quelle tâche vit la console ?", take: "Dans le contrôle, qui répond en mémoire. Une petite tâche du cœur 0 vide cette mémoire vers le port USB.", why: "La console lit les vraies valeurs du contrôle. Un PC qui ne lit plus ne le bloque plus.", other: "Une tâche console à part. Il faudrait lui copier réglages et valeurs apprises."},
  {n: 14, id: "writer", when: "later", state: "new", ask: "Qui écrit en flash quand il y a deux tâches ?", take: "Le contrôle, au repos, comme aujourd'hui.", why: "Une écriture arrête les deux cœurs de toute façon. Une tâche de plus n'y gagne presque rien.", other: "Une tâche d'écriture. Le contrôle reprendrait la main entre deux blocs, au prix de copies en plus."},
  {n: 15, id: "hangcontrol", when: "later", state: "new", ask: "Faut-il couper plus vite quand le contrôle se bloque ?", take: "Oui : la tâche i2c coupe les trois relais si le contrôle n'a pas donné signe de vie depuis 1 s, comptée en passages de la tâche i2c (un par créneau de 2,5 ms) pour qu'une écriture en flash ne compte pas. Un contrôle qui revient le sait, et le café finit en erreur. Au bout de 6 s la carte redémarre.", why: "La tâche i2c passe toutes les 2,5 ms et ne dépend pas du contrôle.", other: "C'est une sécurité de plus, on peut ne pas en vouloir. Garder 6 s, comme la R4 : rien à écrire, mais la pompe peut alors rester en marche 6 s sans régulation, limitée par l'OPV."},
  {n: 16, id: "hangdisplay", when: "later", state: "new", ask: "Que faire si l'affichage se bloque ?", take: "Laisser finir le café. Redémarrer dès que la machine est au repos.", why: "Le contrôle n'a pas besoin de l'écran, et le bouton marche arrête toujours. Si l'affichage se bloque en tenant le bus SPI, la sonde n'est plus lue : la chauffe se coupe après 1 s et le café finit sans elle.", other: "Redémarrer tout de suite. Plus simple, mais un défaut d'écran coûte un café."},
  {n: 17, id: "snapshot", when: "later", state: "new", ask: "Comment l'état passe-t-il à l'affichage ?", take: "Une copie complète toutes les 20 ms, courbes comprises, sous un verrou de quelques microsecondes.", why: "Environ 1 Ko : tout copier est plus simple que de suivre ce qui a changé.", other: "Trois copies qui tournent, sans verrou. Aucune attente, mais plus dur à relire."},
  {n: 18, id: "queue", when: "later", state: "new", ask: "Que faire si la file des demandes est pleine ?", take: "16 places. Pleine : le geste est perdu et compté.", why: "Le contrôle la vide toutes les 5 ms. Pleine, elle dit qu'il est bloqué.", other: "Faire attendre l'affichage. Aucun geste perdu, mais un geste ancien agirait en retard."},
  {n: 19, id: "pushedit", when: "later", state: "new", ask: "Comment lancer un café quand un réglage est ouvert ?", take: "L'affichage envoie le brouillon à chaque cran. À l'appui, le contrôle l'applique puis démarre.", why: "Le café part tout de suite, avec la valeur affichée. Personne n'attend personne.", other: "Le contrôle demande le brouillon au moment de l'appui. Moins d'échanges, mais un dessin en cours retarde la pompe."},
  {n: 21, id: "r4tricks", when: "later", state: "new", ask: "Quels mécanismes de la R4 retirer ?", take: "Ceux de la table de la {S:split}, un par un, après les deux tâches.", why: "Chacun retiré seul se vérifie. Tous ensemble, une faute serait dure à trouver.", other: "Tout garder. Aucun risque, mais du code compliqué sans raison."},
  {n: 22, id: "image", when: "later", state: "new", ask: "Dessiner l'image entière en mémoire ?", take: "Oui, en essai, après les deux tâches. Le garder si l'image reste fluide.", why: "Une image complète s'envoie en 46 ms environ à 20 MHz, 23 ms à 40 MHz, par le calcul. Le suivi de ce qu'il faut effacer disparaît.", other: "Garder le dessin direct, qui marche déjà. Le code reste plus compliqué."},
  {n: 23, id: "psram", when: "later", state: "new", ask: "Exécuter le programme depuis la PSRAM pendant les écritures ?", take: "Non au départ. Y revenir si les mesures montrent un arrêt gênant au repos.", why: "La règle « pas d'écriture pendant un café » suffit. L'option n'est pas dans le socle Arduino fourni.", other: "L'activer. Les cœurs ne s'arrêteraient plus, mais il faut recompiler le socle et tout réessayer."},
  {n: 24, id: "rollback", when: "later", state: "new", ask: "Revenir seul à l'ancien programme quand le nouveau rate le Wi-Fi ?", take: "Oui, après les premiers essais. Le nouveau programme n'est confirmé qu'une fois le Wi-Fi joint. Sinon, retour après 10 min au repos.", why: "Une fois la carte dans la machine, le port USB est moins facile d'accès. Le chargeur de démarrage sait déjà le faire. À savoir : tant que le nouveau n'est pas confirmé, tout redémarrage, même par ON/OFF, ramène aussi l'ancien.", other: "Rester à la reprise par USB. Rien à écrire. Et une box en panne ne peut pas provoquer un retour inutile."},
  {n: 25, id: "name", when: "later", state: "new", ask: "Quand la carte prend-elle le nom coffee-screen ?", take: "Le jour où le pont (le NANO) est débranché pour de bon, par une mise à jour.", why: "Deux cartes du même nom se masquent. Et l'app retrouve alors la machine sans être modifiée.", other: "Apprendre les deux noms à l'app. Ou prendre le nom dès le premier flash, si le NANO ne sert finalement pas."},
  {n: 27, id: "profilelist", when: "later", state: "new", ask: "Comment changer un profil quand il y a deux tâches ?", take: "L'affichage garde sa propre copie de la liste : numéro, nom et ce que les réglages montrent. Le contrôle change le profil au repos, puis publie la nouvelle liste.", why: "Aujourd'hui les deux lisent la même liste. Avec deux tâches, l'affichage pourrait lire un nom pendant que le contrôle le remplace.", other: "Un verrou autour de la liste. Moins de mémoire, mais c'est une donnée partagée, contraire à la règle « tout est copié »."},
];

module.exports = {TITLE, INTRO, INVENTORY, DIAGRAMS, SECTIONS, DECISIONS};
