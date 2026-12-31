#include "nfsps_menu_text.h"

#include "nfsps_language.h"

namespace nfsps {
namespace {

// French, German, Italian, Spanish, Dutch, Swedish, Danish, Hungarian, Czech, Polish, Finnish, Norwegian, Russian
constexpr int kGameLanguages[kMenuTranslations] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 17, 18, 19, 15};
constexpr int kLatinAmericanSpanish = 10;
constexpr std::size_t kSpanishColumn = 3;

constexpr MenuText kTexts[] = {
    // Tabs
    {"General",
     {"Général", "Allgemein", "Generale", "General", "Algemeen", "Allmänt", "Generelt", "Általános", "Obecné",
      "Ogólne", "Yleiset", "Generelt",
      "Общие"}},
    {"Graphics",
     {"Graphismes", "Grafik", "Grafica", "Gráficos", "Beeld", "Grafik", "Grafik", "Grafika", "Grafika", "Grafika",
      "Grafiikka", "Grafikk",
      "Графика"}},
    {"Steering",
     {"Direction", "Lenkung", "Sterzo", "Dirección", "Sturen", "Styrning", "Styring", "Kormányzás", "Řízení",
      "Sterowanie", "Ohjaus", "Styring",
      "Управление"}},
    {"Menu",
     {"Menu", "Menü", "Menu", "Menú", "Menu", "Meny", "Menu", "Menü", "Nabídka", "Menu", "Valikko", "Meny",
      "Меню"}},
    {"Achievements",
     {"Succès", "Erfolge", "Obiettivi", "Logros", "Prestaties", "Prestationer", "Præstationer", "Teljesítmények",
      "Úspěchy", "Osiągnięcia", "Saavutukset", "Prestasjoner",
      "Достижения"}},

    // Rows
    {"Language",
     {"Langue", "Sprache", "Lingua", "Idioma", "Taal", "Språk", "Sprog", "Nyelv", "Jazyk", "Język", "Kieli",
      "Språk",
      "Язык"}},
    {"Gameplay frame cap",
     {"Limite d'images en jeu", "Bildratenlimit im Spiel", "Limite fotogrammi in gioco", "Límite de FPS en el juego",
      "FPS-limiet in het spel", "FPS-gräns i spelet", "FPS-grænse i spillet", "FPS-korlát játék közben",
      "Limit snímků ve hře", "Limit klatek w grze", "Pelin FPS-raja", "FPS-grense i spillet",
      "Лимит кадров в игре"}},
    {"Cutscene frame cap",
     {"Limite d'images des vidéos", "Bildratenlimit in Videos", "Limite fotogrammi nei video",
      "Límite de FPS en los vídeos", "FPS-limiet in filmpjes", "FPS-gräns i filmer", "FPS-grænse i videoer",
      "FPS-korlát az átvezetőkben", "Limit snímků ve videích", "Limit klatek w filmach", "Videoiden FPS-raja",
      "FPS-grense i videoer",
      "Лимит кадров в роликах"}},
    {"Rumble",
     {"Vibrations", "Vibration", "Vibrazione", "Vibración", "Trillen", "Vibration", "Vibration", "Rezgés", "Vibrace",
      "Wibracje", "Tärinä", "Vibrasjon",
      "Вибрация"}},
    {"Rumble intensity",
     {"Intensité des vibrations", "Vibrationsstärke", "Intensità vibrazione", "Intensidad de vibración", "Trilsterkte",
      "Vibrationsstyrka", "Vibrationsstyrke", "Rezgés erőssége", "Síla vibrací", "Siła wibracji",
      "Tärinän voimakkuus", "Vibrasjonsstyrke",
      "Сила вибрации"}},
    {"Button layout",
     {"Disposition des boutons", "Tastenbelegung", "Disposizione tasti", "Disposición de botones", "Knopindeling",
      "Knapplayout", "Knaplayout", "Gombkiosztás", "Rozložení tlačítek", "Układ przycisków", "Painikeasettelu",
      "Knappeoppsett",
      "Раскладка кнопок"}},
    {"Inner dead zone",
     {"Zone morte intérieure", "Innere Totzone", "Zona morta interna", "Zona muerta interior", "Binnenste dode zone",
      "Inre dödzon", "Indre dødzone", "Belső holtzóna", "Vnitřní mrtvá zóna", "Wewnętrzna martwa strefa",
      "Sisempi kuollut alue", "Indre dødsone",
      "Внутренняя мёртвая зона"}},
    {"Anti-dead zone",
     {"Anti-zone morte", "Anti-Totzone", "Anti-zona morta", "Antizona muerta", "Anti-dode zone", "Antidödzon",
      "Anti-dødzone", "Holtzóna-ellensúly", "Kompenzace mrtvé zóny", "Kompensacja martwej strefy",
      "Kuolleen alueen ohitus", "Anti-dødsone",
      "Анти-мёртвая зона"}},
    {"Outer dead zone",
     {"Zone morte extérieure", "Äußere Totzone", "Zona morta esterna", "Zona muerta exterior", "Buitenste dode zone",
      "Yttre dödzon", "Ydre dødzone", "Külső holtzóna", "Vnější mrtvá zóna", "Zewnętrzna martwa strefa",
      "Ulompi kuollut alue", "Ytre dødsone",
      "Внешняя мёртвая зона"}},
    {"Steering curve",
     {"Courbe de direction", "Lenkkurve", "Curva di sterzo", "Curva de dirección", "Stuurcurve", "Styrkurva",
      "Styrekurve", "Kormányzási görbe", "Křivka řízení", "Krzywa sterowania", "Ohjauskäyrä", "Styrekurve",
      "Кривая руления"}},
    {"Antialiasing",
     {"Anticrénelage", "Kantenglättung", "Antialiasing", "Suavizado de bordes", "Randverzachting", "Kantutjämning",
      "Kantudjævning", "Élsimítás", "Vyhlazování hran", "Wygładzanie krawędzi", "Reunojen pehmennys",
      "Kantutjevning",
      "Сглаживание"}},
    {"Sky glow",
     {"Lueur du ciel", "Himmelsleuchten", "Bagliore del cielo", "Resplandor del cielo", "Hemelgloed", "Himmelssken",
      "Himmelskær", "Égbolt ragyogása", "Záře oblohy", "Poświata nieba", "Taivaan hehku", "Himmelglød",
      "Свечение неба"}},
    {"Color filter",
     {"Filtre de couleur", "Farbfilter", "Filtro colore", "Filtro de color", "Kleurfilter", "Färgfilter",
      "Farvefilter", "Színszűrő", "Barevný filtr", "Filtr kolorów", "Värisuodatin", "Fargefilter",
      "Цветовой фильтр"}},
    {"Post-processing",
     {"Post-traitement", "Nachbearbeitung", "Post-elaborazione", "Posprocesado", "Nabewerking", "Efterbehandling",
      "Efterbehandling", "Utófeldolgozás", "Následné zpracování", "Przetwarzanie końcowe", "Jälkikäsittely",
      "Etterbehandling",
      "Постобработка"}},
    {"Brightness",
     {"Luminosité", "Helligkeit", "Luminosità", "Brillo", "Helderheid", "Ljusstyrka", "Lysstyrke", "Fényerő", "Jas",
      "Jasność", "Kirkkaus", "Lysstyrke",
      "Яркость"}},
    {"Contrast",
     {"Contraste", "Kontrast", "Contrasto", "Contraste", "Contrast", "Kontrast", "Kontrast", "Kontraszt", "Kontrast",
      "Kontrast", "Kontrasti", "Kontrast",
      "Контраст"}},
    {"Saturation",
     {"Saturation", "Sättigung", "Saturazione", "Saturación", "Verzadiging", "Mättnad", "Mætning", "Telítettség",
      "Sytost", "Nasycenie", "Kylläisyys", "Metning",
      "Насыщенность"}},
    {"Vibrance",
     {"Vibrance", "Dynamik", "Vividezza", "Intensidad", "Levendigheid", "Lyster", "Livlighed", "Élénkség", "Živost",
      "Jaskrawość", "Eloisuus", "Livlighet",
      "Сочность"}},
    {"Temperature",
     {"Température", "Farbtemperatur", "Temperatura", "Temperatura", "Kleurtemperatuur", "Färgtemperatur",
      "Farvetemperatur", "Színhőmérséklet", "Teplota barev", "Temperatura barw", "Värilämpötila",
      "Fargetemperatur",
      "Температура"}},
    {"Gamma",
     {"Gamma", "Gamma", "Gamma", "Gamma", "Gamma", "Gamma", "Gamma", "Gamma", "Gama", "Gamma", "Gamma", "Gamma",
      "Гамма"}},
    {"Vignette",
     {"Vignettage", "Vignette", "Vignettatura", "Viñeta", "Vignet", "Vinjett", "Vignet", "Vignettálás", "Vinětace",
      "Winieta", "Vinjetointi", "Vignett",
      "Виньетка"}},
    {"Scanlines",
     {"Lignes de balayage", "Bildzeilen", "Linee di scansione", "Líneas de barrido", "Beeldlijnen", "Bildlinjer",
      "Billedlinjer", "Képsorok", "Řádkování", "Linie obrazu", "Juovat", "Bildelinjer",
      "Строки развёртки"}},
    {"Menu style",
     {"Style du menu", "Menüstil", "Stile del menu", "Estilo del menú", "Menustijl", "Menystil", "Menustil",
      "Menü stílusa", "Styl nabídky", "Styl menu", "Valikon tyyli", "Menystil",
      "Стиль меню"}},
    {"Background opacity",
     {"Opacité du fond", "Deckkraft des Hintergrunds", "Opacità dello sfondo", "Opacidad del fondo",
      "Dekking achtergrond", "Bakgrundens opacitet", "Baggrundens opacitet", "Háttér átlátszatlansága",
      "Krytí pozadí", "Krycie tła", "Taustan peittävyys", "Bakgrunnens dekkevne",
      "Непрозрачность фона"}},
    {"Open with",
     {"Ouvrir avec", "Öffnen mit", "Apri con", "Abrir con", "Openen met", "Öppna med", "Åbn med", "Megnyitás",
      "Otevřít pomocí", "Otwieranie", "Avaa painikkeilla", "Åpne med",
      "Открывать кнопками"}},
    {"FPS counter",
     {"Compteur de FPS", "FPS-Anzeige", "Contatore FPS", "Contador de FPS", "FPS-teller", "FPS-räknare",
      "FPS-tæller", "FPS-számláló", "Počítadlo FPS", "Licznik FPS", "FPS-laskuri", "FPS-teller",
      "Счётчик FPS"}},

    // Values
    {"Automatic",
     {"Automatique", "Automatisch", "Automatica", "Automático", "Automatisch", "Automatiskt", "Automatisk",
      "Automatikus", "Automaticky", "Automatycznie", "Automaattinen", "Automatisk",
      "Авто"}},
    {"Uncapped",
     {"Sans limite", "Unbegrenzt", "Senza limite", "Sin límite", "Onbeperkt", "Obegränsat", "Ubegrænset",
      "Korlátlan", "Bez omezení", "Bez limitu", "Rajoittamaton", "Ubegrenset",
      "Без лимита"}},
    {"Off",
     {"Désactivé", "Aus", "No", "No", "Uit", "Av", "Fra", "Ki", "Vypnuto", "Wył.", "Pois", "Av",
      "Выкл."}},
    {"On",
     {"Activé", "Ein", "Sì", "Sí", "Aan", "På", "Til", "Be", "Zapnuto", "Wł.", "Päällä", "På",
      "Вкл."}},
    {"Switch labels",
     {"Lettres Switch", "Switch-Buchstaben", "Lettere Switch", "Letras de Switch", "Switch-letters",
      "Switch-bokstäver", "Switch-bogstaver", "Switch-betűk", "Písmena Switch", "Litery Switch", "Switch-kirjaimet",
      "Switch-bokstaver",
      "Как на Switch"}},
    {"Xbox positions",
     {"Positions Xbox", "Xbox-Positionen", "Posizioni Xbox", "Posiciones de Xbox", "Xbox-posities",
      "Xbox-positioner", "Xbox-placering", "Xbox-elrendezés", "Pozice Xbox", "Pozycje Xbox", "Xbox-sijainnit",
      "Xbox-plassering",
      "Как на Xbox"}},
    {"Original",
     {"Original", "Original", "Originale", "Original", "Origineel", "Original", "Original", "Eredeti", "Původní",
      "Oryginalny", "Alkuperäinen", "Original",
      "Оригинал"}},
    {"Natural",
     {"Naturel", "Natürlich", "Naturale", "Natural", "Natuurlijk", "Naturlig", "Naturlig", "Természetes",
      "Přirozené", "Naturalny", "Luonnollinen", "Naturlig",
      "Естественно"}},
    {"Soft",
     {"Doux", "Sanft", "Tenue", "Suave", "Zacht", "Mjuk", "Blød", "Lágy", "Jemné", "Delikatny", "Pehmeä", "Myk",
      "Мягко"}},
    {"Cinema",
     {"Cinéma", "Kino", "Cinema", "Cine", "Bioscoop", "Bio", "Biograf", "Mozi", "Kino", "Kino", "Elokuva",
      "Kino",
      "Кино"}},
    {"Sepia",
     {"Sépia", "Sepia", "Seppia", "Sepia", "Sepia", "Sepia", "Sepia", "Szépia", "Sépie", "Sepia", "Seepia",
      "Sepia",
      "Сепия"}},
    {"Cool",
     {"Froid", "Kühl", "Freddo", "Frío", "Koel", "Kall", "Kølig", "Hideg", "Studené", "Zimny", "Viileä", "Kjølig",
      "Холодно"}},
    {"Warm",
     {"Chaud", "Warm", "Caldo", "Cálido", "Warm", "Varm", "Varm", "Meleg", "Teplé", "Ciepły", "Lämmin", "Varm",
      "Тепло"}},
    {"Vivid",
     {"Vif", "Lebhaft", "Vivace", "Vivo", "Levendig", "Livfull", "Livlig", "Élénk", "Živé", "Żywy", "Eloisa",
      "Livlig",
      "Ярко"}},
    {"Custom",
     {"Personnalisé", "Eigene", "Personalizzato", "Personalizado", "Aangepast", "Anpassad", "Tilpasset", "Egyéni",
      "Vlastní", "Własny", "Mukautettu", "Tilpasset",
      "Свой"}},

    // Help: at most two lines in every menu style
    {"The languages on your disc. Automatic is English. Save, then restart the game to apply it.",
     {nullptr, nullptr, nullptr,
      "Los idiomas de tu disco. Automático es inglés. Guarda y reinicia el juego para aplicarlo."}},
    {"The languages on your disc. Automatic follows the console, or uses German. Save, then restart the game to "
     "apply it.",
     {"Les langues de votre disque. Automatique suit la console, sinon l'allemand. Enregistrez, puis relancez le "
      "jeu.",
      "Die Sprachen deiner Disc. Automatisch folgt der Konsole, sonst Deutsch. Speichere und starte das Spiel neu."}},
    {"The languages on your disc. Automatic follows the console, or uses Italian. Save, then restart the game to "
     "apply it.",
     {nullptr, nullptr,
      "Le lingue del tuo disco. Automatica segue la console, altrimenti italiano. Salva e riavvia il gioco.",
      "Los idiomas de tu disco. Automático sigue a la consola o usa italiano. Guarda y reinicia el juego."}},
    {"The languages on your disc. Automatic follows the console, or uses English. Save, then restart the game to "
     "apply it.",
     {nullptr, nullptr, nullptr, nullptr,
      "De talen op je disc. Automatisch volgt de console, anders Engels. Sla op en start het spel opnieuw.",
      "Språken på din skiva. Automatiskt följer konsolen, annars engelska. Spara och starta om spelet.",
      "Sprogene på din disc. Automatisk følger konsollen, ellers engelsk. Gem, og genstart spillet.",
      "A lemezeden lévő nyelvek. Az Automatikus a konzolt követi, különben angol. Mentsd el, majd indítsd újra a "
      "játékot.",
      "Jazyky na tvém disku. Automaticky se řídí konzolí, jinak angličtina. Ulož a restartuj hru.",
      "Języki na twojej płycie. Automatycznie: język konsoli, a jeśli go brak, angielski. Zapisz i uruchom grę "
      "ponownie.",
      "Levysi kielet. Automaattinen seuraa konsolin kieltä, muuten englanti. Tallenna ja käynnistä peli uudelleen.",
      "Språkene på disken din. Automatisk følger konsollen, ellers engelsk. Lagre og start spillet på nytt."}},
    {"Your disc has Russian only.",
     {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
      "На вашем диске только русский язык."}},
    {"Frame limit in races and menus. 30 FPS matches the Xbox 360. Auto 60 FPS runs up to 60 when the "
     "console keeps up. Uncapped removes the limit.",
     {"Limite en course et dans les menus. 30 FPS : comme sur Xbox 360. Auto 60 FPS : jusqu'à 60 si la console suit. "
      "Sans limite : aucune restriction.",
      "Limit in Rennen und Menüs. 30 FPS entspricht der Xbox 360. Auto 60 FPS erreicht bis zu 60, wenn die Konsole "
      "mithält. Unbegrenzt hebt das Limit auf.",
      "Limite in gara e nei menu. 30 FPS è come su Xbox 360. Auto 60 FPS arriva a 60 se la console ce la fa. Senza "
      "limite lo rimuove.",
      "Límite en carreras y menús. 30 FPS es como en Xbox 360. Auto 60 FPS llega a 60 si la consola puede. Sin "
      "límite lo elimina.",
      "Limiet in races en menu's. 30 FPS is als op de Xbox 360. Auto 60 FPS haalt tot 60 als de console het "
      "bijhoudt. Onbeperkt heft de limiet op.",
      "Gräns i lopp och menyer. 30 FPS är som på Xbox 360. Auto 60 FPS når upp till 60 när konsolen hinner med. "
      "Obegränsat tar bort gränsen.",
      "Grænse i løb og menuer. 30 FPS er som på Xbox 360. Auto 60 FPS når op til 60, når konsollen kan følge med. "
      "Ubegrænset fjerner grænsen.",
      "Korlát versenyen és menükben. A 30 FPS az Xbox 360-nak felel meg. Az Auto 60 FPS 60-ig megy, ha a konzol "
      "bírja. A Korlátlan megszünteti.",
      "Limit v závodech a nabídkách. 30 FPS odpovídá Xboxu 360. Auto 60 FPS běží až na 60, když konzole stíhá. Bez "
      "omezení limit ruší.",
      "Limit w wyścigach i menu. 30 FPS jak na Xboksie 360. Auto 60 FPS daje do 60, gdy konsola nadąża. Bez limitu "
      "usuwa ograniczenie.",
      "Raja kisoissa ja valikoissa. 30 FPS vastaa Xbox 360:tä. Auto 60 FPS yltää 60:een, kun konsoli pysyy mukana. "
      "Rajoittamaton poistaa rajan.",
      "Grense i løp og menyer. 30 FPS er som på Xbox 360. Auto 60 FPS når opptil 60 når konsollen klarer det. "
      "Ubegrenset fjerner grensen.",
      "Лимит кадров в гонках и меню. 30 FPS — как на Xbox 360. «Авто 60 FPS» — до 60, если консоль справляется. «Без лимита» снимает ограничение."}},
    {"Frame limit while the game plays video cutscenes.",
     {"Limite d'images pendant les vidéos du jeu.", "Bildratenlimit, während das Spiel Videos abspielt.",
      "Limite di fotogrammi durante i video del gioco.", "Límite de FPS mientras el juego reproduce vídeos.",
      "FPS-limiet terwijl het spel filmpjes afspeelt.", "FPS-gräns medan spelet visar filmer.",
      "FPS-grænse, mens spillet viser videoer.", "FPS-korlát a játék videói közben.",
      "Limit snímků při přehrávání videí ve hře.", "Limit klatek podczas filmów w grze.",
      "FPS-raja pelin videoiden aikana.", "FPS-grense mens spillet viser videoer.",
      "Лимит кадров во время видеороликов."}},
    {"Controller rumble.",
     {"Vibrations de la manette.", "Vibration des Controllers.", "Vibrazione del controller.",
      "Vibración del mando.", "Trillen van de controller.", "Handkontrollens vibration.",
      "Vibration i controlleren.", "A kontroller rezgése.", "Vibrace ovladače.", "Wibracje kontrolera.",
      "Ohjaimen tärinä.", "Vibrasjon i kontrolleren.",
      "Вибрация контроллера."}},
    {"How strong the rumble is, 5 to 100 %. Changing it gives a short preview on the controller.",
     {"Force des vibrations, de 5 à 100 %. La modifier donne un court aperçu sur la manette.",
      "Stärke der Vibration, 5 bis 100 %. Beim Ändern vibriert der Controller kurz zur Probe.",
      "Forza della vibrazione, da 5 a 100 %. Modificandola si sente una breve prova sul controller.",
      "Fuerza de la vibración, de 5 a 100 %. Al cambiarla se nota una breve prueba en el mando.",
      "Hoe sterk het trillen is, 5 tot 100 %. Bij wijzigen trilt de controller kort als voorbeeld.",
      "Hur stark vibrationen är, 5 till 100 %. När du ändrar den känns ett kort prov i handkontrollen.",
      "Hvor kraftig vibrationen er, 5 til 100 %. Ved ændring mærkes en kort prøve i controlleren.",
      "A rezgés ereje, 5 és 100 % között. Módosításkor a kontroller röviden megmutatja.",
      "Síla vibrací, 5 až 100 %. Při změně ovladač krátce předvede výsledek.",
      "Siła wibracji, od 5 do 100 %. Po zmianie kontroler krótko ją zademonstruje.",
      "Tärinän voimakkuus, 5-100 %. Muutettaessa ohjain antaa lyhyen näytteen.",
      "Hvor kraftig vibrasjonen er, 5 til 100 %. Når du endrer den, kjenner du en kort prøve i kontrolleren.",
      "Сила вибрации, от 5 до 100 %. При изменении контроллер коротко вибрирует."}},
    {"Switch labels: A is A. Xbox positions: the bottom face button acts as A, like on an Xbox pad.",
     {"Lettres Switch : A reste A. Positions Xbox : le bouton du bas sert de A, comme sur une manette Xbox.",
      "Switch-Buchstaben: A ist A. Xbox-Positionen: Die untere Taste ist A, wie beim Xbox-Controller.",
      "Lettere Switch: A è A. Posizioni Xbox: il tasto in basso fa da A, come su un controller Xbox.",
      "Letras de Switch: A es A. Posiciones de Xbox: el botón inferior hace de A, como en un mando de Xbox.",
      "Switch-letters: A is A. Xbox-posities: de onderste knop werkt als A, zoals op een Xbox-controller.",
      "Switch-bokstäver: A är A. Xbox-positioner: den nedre knappen är A, som på en Xbox-kontroll.",
      "Switch-bogstaver: A er A. Xbox-placering: den nederste knap er A, som på en Xbox-controller.",
      "Switch-betűk: az A az A. Xbox-elrendezés: az alsó gomb az A, mint az Xbox-kontrolleren.",
      "Písmena Switch: A je A. Pozice Xbox: spodní tlačítko funguje jako A, jako na ovladači Xbox.",
      "Litery Switch: A to A. Pozycje Xbox: dolny przycisk działa jako A, jak na padzie Xbox.",
      "Switch-kirjaimet: A on A. Xbox-sijainnit: alin painike toimii A:na, kuten Xbox-ohjaimessa.",
      "Switch-bokstaver: A er A. Xbox-plassering: den nederste knappen er A, som på en Xbox-kontroller.",
      "Как на Switch: A — это A. Как на Xbox: нижняя кнопка работает как A."}},
    {"Left stick travel ignored around the centre, so a resting stick sends nothing. Needed with an "
     "anti-dead zone (5-8 %).",
     {"Course du stick gauche ignorée près du centre : au repos, il n'envoie rien. Nécessaire avec une anti-zone "
      "morte (5-8 %).",
      "Ignorierter Weg des linken Sticks um die Mitte, damit er in Ruhe nichts sendet. Mit Anti-Totzone nötig "
      "(5-8 %).",
      "Corsa della levetta sinistra ignorata al centro: a riposo non invia nulla. Serve con l'anti-zona morta "
      "(5-8 %).",
      "Recorrido del stick izquierdo ignorado cerca del centro: en reposo no envía nada. Necesario con antizona "
      "muerta (5-8 %).",
      "Beweging van de linkerstick die rond het midden wordt genegeerd. Nodig bij een anti-dode zone (5-8 %).",
      "Vänster spaks rörelse som ignoreras runt mitten, så att en spak i vila inte skickar något. Behövs med "
      "antidödzon (5-8 %).",
      "Venstre stiks bevægelse, der ignoreres omkring midten, så et stik i hvile intet sender. Kræves med "
      "anti-dødzone (5-8 %).",
      "A bal kar középen figyelmen kívül hagyott útja, így nyugalomban nem küld semmit. Holtzóna-ellensúlyhoz "
      "kell (5-8 %).",
      "Pohyb levé páčky kolem středu, který se ignoruje, takže v klidu nic neposílá. Nutné při kompenzaci (5-8 %).",
      "Ruch lewej gałki ignorowany wokół środka, by w spoczynku nic nie wysyłała. Potrzebne przy kompensacji "
      "(5-8 %).",
      "Vasemman tatin liike, joka ohitetaan keskellä, jotta levossa oleva tatti ei lähetä mitään. Tarvitaan "
      "ohituksen kanssa (5-8 %).",
      "Venstre stikkes bevegelse som ignoreres rundt midten, så en stikke i ro ikke sender noe. Trengs med "
      "anti-dødsone (5-8 %).",
      "Ход левого стика у центра, который не учитывается: в покое стик ничего не передаёт. Нужна вместе с анти-мёртвой зоной (5-8 %)."}},
    {"Where the output starts once past the dead zone. Set it near the game's own dead zone (about "
     "20-24 %) so small corrections steer.",
     {"Valeur de départ une fois la zone morte passée. Réglez-la près de celle du jeu (20-24 %) pour que les petites "
      "corrections agissent.",
      "Startwert nach der Totzone. Stelle ihn nahe an die Totzone des Spiels (etwa 20-24 %), damit kleine "
      "Korrekturen lenken.",
      "Valore iniziale superata la zona morta. Impostalo vicino a quella del gioco (circa 20-24 %) perché le "
      "piccole correzioni sterzino.",
      "Valor inicial al salir de la zona muerta. Ponlo cerca de la del juego (20-24 %) para que las pequeñas "
      "correcciones giren.",
      "Beginwaarde voorbij de dode zone. Zet hem dicht bij die van het spel (circa 20-24 %), zodat kleine correcties "
      "sturen.",
      "Startvärdet efter dödzonen. Ställ det nära spelets egen dödzon (cirka 20-24 %) så att små korrigeringar "
      "styr.",
      "Startværdien efter dødzonen. Sæt den tæt på spillets egen dødzone (ca. 20-24 %), så små korrektioner "
      "styrer.",
      "A holtzóna utáni kezdőérték. Állítsd a játék saját holtzónája közelébe (kb. 20-24 %), hogy a kis korrekciók "
      "is hassanak.",
      "Počáteční hodnota za mrtvou zónou. Nastav ji blízko mrtvé zóny hry (asi 20-24 %), aby fungovaly i malé "
      "korekce.",
      "Wartość początkowa za martwą strefą. Ustaw ją blisko strefy samej gry (ok. 20-24 %), by działały małe "
      "korekty.",
      "Alkuarvo kuolleen alueen jälkeen. Aseta se lähelle pelin omaa aluetta (noin 20-24 %), jotta pienet "
      "korjaukset ohjaavat.",
      "Startverdien etter dødsonen. Sett den nær spillets egen dødsone (ca. 20-24 %), så små korreksjoner "
      "styrer.",
      "С какого значения начинается сигнал после мёртвой зоны. Задайте близко к мёртвой зоне игры (20-24 %), чтобы работали и малые движения."}},
    {"Travel at the edge that already counts as fully pushed, for sticks that never reach the full "
     "range.",
     {"Course au bord déjà comptée comme maximale, pour les sticks qui n'atteignent jamais la fin.",
      "Weg am Rand, der schon als voll gedrückt zählt, für Sticks, die nie ganz ausschlagen.",
      "Corsa al bordo già considerata massima, per le levette che non arrivano mai a fondo.",
      "Recorrido del borde que ya cuenta como máximo, para sticks que nunca llegan al tope.",
      "Beweging aan de rand die al als volledig telt, voor sticks die nooit het maximum halen.",
      "Rörelse vid kanten som redan räknas som fullt utslag, för spakar som aldrig når ända ut.",
      "Bevægelse ved kanten, der allerede tæller som fuldt udslag, for stik, der aldrig når helt ud.",
      "A szélső út, amely már teljes kitérésnek számít, olyan karokhoz, amelyek nem érik el a végét.",
      "Pohyb u okraje, který se už počítá jako plný, pro páčky, které nikdy nedosáhnou maxima.",
      "Ruch przy krawędzi liczony już jako pełny, dla gałek, które nigdy nie osiągają maksimum.",
      "Reunan liike, joka lasketaan jo täydeksi, tateille, jotka eivät koskaan yllä ääriasentoon.",
      "Bevegelse ved kanten som alt teller som fullt utslag, for stikker som aldri når helt ut.",
      "Ход у края, который уже считается полным, для стиков, не доходящих до конца."}},
    {"Response over the stick travel. 1.00 is linear, above 1 is finer near the centre, below 1 is "
     "quicker near the centre.",
     {"Réponse selon la course du stick. 1.00 est linéaire ; au-dessus, plus fine au centre ; en dessous, plus "
      "vive.",
      "Reaktion über den Stickweg. 1.00 ist linear, über 1 feiner in der Mitte, unter 1 schneller in der Mitte.",
      "Risposta lungo la corsa. 1.00 è lineare, sopra 1 è più fine al centro, sotto 1 è più rapida al centro.",
      "Respuesta según el recorrido. 1.00 es lineal, más de 1 es más fina en el centro, menos de 1 es más rápida.",
      "Reactie over de stickbeweging. 1.00 is lineair, boven 1 fijner in het midden, onder 1 sneller in het midden.",
      "Respons över spakens rörelse. 1.00 är linjär, över 1 finare vid mitten, under 1 snabbare vid mitten.",
      "Respons over stikkets bevægelse. 1.00 er lineær, over 1 finere ved midten, under 1 hurtigere ved midten.",
      "Válasz a kar útja mentén. Az 1.00 lineáris, 1 felett középen finomabb, 1 alatt középen gyorsabb.",
      "Odezva v průběhu pohybu. 1.00 je lineární, nad 1 je u středu jemnější, pod 1 je u středu rychlejší.",
      "Reakcja na ruch gałki. 1.00 jest liniowa, powyżej 1 dokładniejsza przy środku, poniżej 1 szybsza.",
      "Vaste tatin liikkeellä. 1.00 on lineaarinen, yli 1 tarkempi keskellä, alle 1 nopeampi keskellä.",
      "Respons over stikkens bevegelse. 1.00 er lineær, over 1 finere nær midten, under 1 raskere nær midten.",
      "Отклик по ходу стика. 1.00 — линейно, больше 1 — точнее у центра, меньше 1 — резче у центра."}},
    {"FXAA smooths jagged edges for a small GPU cost.",
     {"FXAA lisse les bords crénelés pour un faible coût GPU.",
      "FXAA glättet gezackte Kanten bei geringer GPU-Last.",
      "FXAA ammorbidisce i bordi seghettati con un piccolo costo per la GPU.",
      "FXAA suaviza los bordes dentados con un pequeño coste de GPU.",
      "FXAA verzacht kartelranden en kost weinig GPU-kracht.",
      "FXAA jämnar ut taggiga kanter till en liten GPU-kostnad.",
      "FXAA udjævner takkede kanter for en lille GPU-omkostning.",
      "Az FXAA kevés GPU-terheléssel simítja a recés éleket.", "FXAA vyhladí zubaté hrany za malou cenu výkonu GPU.",
      "FXAA wygładza postrzępione krawędzie małym kosztem GPU.",
      "FXAA pehmentää sahalaitaisia reunoja pienellä GPU-kuormalla.",
      "FXAA jevner ut taggete kanter for en liten GPU-kostnad.",
      "FXAA сглаживает края и почти не нагружает GPU."}},
    {"Natural removes the saturated blue fringe on trees and roofs. Original matches the Xbox 360. Soft "
     "keeps almost no sky halo.",
     {"Naturel retire la frange bleue des arbres et des toits. Original : comme sur Xbox 360. Doux ne garde presque "
      "aucun halo.",
      "Natürlich entfernt den blauen Saum an Bäumen und Dächern. Original entspricht der Xbox 360. Sanft lässt kaum "
      "Schein.",
      "Naturale toglie il bordo blu da alberi e tetti. Originale è come su Xbox 360. Tenue lascia pochissimo "
      "alone.",
      "Natural quita el borde azul de árboles y tejados. Original es como en Xbox 360. Suave casi no deja halo.",
      "Natuurlijk verwijdert de blauwe rand bij bomen en daken. Origineel is als op de Xbox 360. Zacht laat bijna "
      "geen gloed.",
      "Naturlig tar bort den blå kanten på träd och tak. Original är som på Xbox 360. Mjuk lämnar nästan inget "
      "sken.",
      "Naturlig fjerner den blå kant på træer og tage. Original er som på Xbox 360. Blød efterlader næsten intet "
      "skær.",
      "A Természetes eltünteti a kék szegélyt a fákról és tetőkről. Az Eredeti az Xbox 360-é. A Lágy alig hagy "
      "fényt.",
      "Přirozené odstraní modrý lem na stromech a střechách. Původní odpovídá Xboxu 360. Jemné nechá jen slabou "
      "záři.",
      "Naturalny usuwa niebieską obwódkę drzew i dachów. Oryginalny jak na Xboksie 360. Delikatny prawie bez "
      "poświaty.",
      "Luonnollinen poistaa sinisen reunan puista ja katoista. Alkuperäinen vastaa Xbox 360:tä. Pehmeä jättää "
      "tuskin hehkua.",
      "Naturlig fjerner den blå kanten på trær og tak. Original er som på Xbox 360. Myk etterlater nesten ingen "
      "glød.",
      "«Естественно» убирает синюю кайму на деревьях и крышах. «Оригинал» — как на Xbox 360. «Мягко» почти убирает ореол неба."}},
    {"The game's yellow tint, desaturation and vignette. Soft applies it at half strength. No cost.",
     {"Teinte jaune, désaturation et vignettage du jeu. Doux l'applique à moitié. Aucun coût.",
      "Gelbstich, Entsättigung und Vignette des Spiels. Sanft nutzt die halbe Stärke. Keine Leistungskosten.",
      "Tinta gialla, desaturazione e vignettatura del gioco. Tenue le applica a metà. Nessun costo.",
      "El tono amarillo, la desaturación y la viñeta del juego. Suave los aplica a la mitad. Sin coste.",
      "De gele tint, lagere verzadiging en vignet van het spel. Zacht past dit half toe. Kost niets.",
      "Spelets gula ton, lägre mättnad och vinjett. Mjuk använder halva styrkan. Kostar ingenting.",
      "Spillets gule tone, lavere mætning og vignet. Blød bruger halv styrke. Koster intet.",
      "A játék sárga árnyalata, fakítása és vignettálása. A Lágy félerővel alkalmazza. Nem terhel.",
      "Žlutý nádech, nižší sytost a vinětace hry. Jemné použije poloviční sílu. Bez vlivu na výkon.",
      "Żółty odcień, mniejsze nasycenie i winieta gry. Delikatny używa połowy siły. Bez kosztu.",
      "Pelin keltainen sävy, haalennus ja vinjetointi. Pehmeä käyttää puolta voimaa. Ei kuormita.",
      "Spillets gule tone, lavere metning og vignett. Myk bruker halv styrke. Koster ingenting.",
      "Жёлтый оттенок, приглушённые цвета и виньетка игры. «Мягко» — вполсилы. Не влияет на скорость."}},
    {"Image look presets. Custom unlocks the sliders below.",
     {"Styles d'image prédéfinis. Personnalisé débloque les réglages ci-dessous.",
      "Vorgefertigte Bildstile. Eigene schaltet die Regler darunter frei.",
      "Stili d'immagine predefiniti. Personalizzato sblocca i controlli sottostanti.",
      "Estilos de imagen predefinidos. Personalizado desbloquea los ajustes de abajo.",
      "Vooraf ingestelde beeldstijlen. Aangepast ontgrendelt de regelaars hieronder.",
      "Färdiga bildstilar. Anpassad låser upp reglagen nedanför.",
      "Færdige billedstile. Tilpasset låser op for skyderne nedenfor.",
      "Előre beállított képstílusok. Az Egyéni megnyitja az alábbi csúszkákat.",
      "Přednastavené styly obrazu. Vlastní odemkne posuvníky níže.",
      "Gotowe style obrazu. Własny odblokowuje suwaki poniżej.",
      "Valmiit kuvatyylit. Mukautettu avaa alla olevat säätimet.",
      "Ferdige bildestiler. Tilpasset låser opp glidebryterne nedenfor.",
      "Готовые стили изображения. «Свой» открывает ползунки ниже."}},
    {"Custom: brightness added to the image.",
     {"Personnalisé : luminosité ajoutée à l'image.", "Eigene: zusätzliche Helligkeit des Bildes.",
      "Personalizzato: luminosità aggiunta all'immagine.", "Personalizado: brillo añadido a la imagen.",
      "Aangepast: extra helderheid van het beeld.", "Anpassad: ljusstyrka som läggs till i bilden.",
      "Tilpasset: lysstyrke, der føjes til billedet.", "Egyéni: a képhez adott fényerő.",
      "Vlastní: jas přidaný k obrazu.", "Własny: jasność dodana do obrazu.",
      "Mukautettu: kuvaan lisätty kirkkaus.", "Tilpasset: lysstyrke som legges til bildet.",
      "Свой стиль: добавляет яркость."}},
    {"Custom: contrast around middle grey.",
     {"Personnalisé : contraste autour du gris moyen.", "Eigene: Kontrast um das mittlere Grau.",
      "Personalizzato: contrasto attorno al grigio medio.", "Personalizado: contraste en torno al gris medio.",
      "Aangepast: contrast rond middengrijs.", "Anpassad: kontrast kring mellangrått.",
      "Tilpasset: kontrast omkring mellemgrå.", "Egyéni: kontraszt a középszürke körül.",
      "Vlastní: kontrast kolem střední šedé.", "Własny: kontrast wokół średniej szarości.",
      "Mukautettu: kontrasti keskiharmaan ympärillä.", "Tilpasset: kontrast rundt mellomgrått.",
      "Свой стиль: контраст относительно средне-серого."}},
    {"Custom: saturation. 0.00 is black and white.",
     {"Personnalisé : saturation. 0.00 donne du noir et blanc.", "Eigene: Sättigung. 0.00 ist schwarz-weiß.",
      "Personalizzato: saturazione. 0.00 è bianco e nero.", "Personalizado: saturación. 0.00 es blanco y negro.",
      "Aangepast: verzadiging. 0.00 is zwart-wit.", "Anpassad: mättnad. 0.00 är svartvitt.",
      "Tilpasset: mætning. 0.00 er sort-hvid.", "Egyéni: telítettség. A 0.00 fekete-fehér.",
      "Vlastní: sytost. 0.00 je černobílá.", "Własny: nasycenie. 0.00 to obraz czarno-biały.",
      "Mukautettu: kylläisyys. 0.00 on mustavalkoinen.", "Tilpasset: metning. 0.00 er svart-hvitt.",
      "Свой стиль: насыщенность. 0.00 — чёрно-белое изображение."}},
    {"Custom: boosts the least saturated colours most.",
     {"Personnalisé : renforce surtout les couleurs les moins saturées.",
      "Eigene: verstärkt vor allem die blassen Farben.", "Personalizzato: ravviva soprattutto i colori meno saturi.",
      "Personalizado: realza sobre todo los colores menos saturados.",
      "Aangepast: versterkt vooral de minst verzadigde kleuren.",
      "Anpassad: förstärker främst de minst mättade färgerna.",
      "Tilpasset: forstærker især de mindst mættede farver.", "Egyéni: főleg a fakó színeket erősíti.",
      "Vlastní: nejvíc posílí nejméně syté barvy.", "Własny: wzmacnia głównie najmniej nasycone kolory.",
      "Mukautettu: vahvistaa eniten haaleimpia värejä.", "Tilpasset: forsterker mest de minst mettede fargene.",
      "Свой стиль: усиливает прежде всего бледные цвета."}},
    {"Custom: warmer (+) or cooler (-).",
     {"Personnalisé : plus chaud (+) ou plus froid (-).", "Eigene: wärmer (+) oder kühler (-).",
      "Personalizzato: più caldo (+) o più freddo (-).", "Personalizado: más cálido (+) o más frío (-).",
      "Aangepast: warmer (+) of koeler (-).", "Anpassad: varmare (+) eller kallare (-).",
      "Tilpasset: varmere (+) eller køligere (-).", "Egyéni: melegebb (+) vagy hidegebb (-).",
      "Vlastní: teplejší (+) nebo studenější (-).", "Własny: cieplej (+) lub zimniej (-).",
      "Mukautettu: lämpimämpi (+) tai viileämpi (-).", "Tilpasset: varmere (+) eller kjøligere (-).",
      "Свой стиль: теплее (+) или холоднее (-)."}},
    {"Custom: above 1 brightens the mid-tones.",
     {"Personnalisé : au-dessus de 1, éclaircit les tons moyens.", "Eigene: über 1 hellt die Mitteltöne auf.",
      "Personalizzato: sopra 1 schiarisce i mezzitoni.", "Personalizado: más de 1 aclara los tonos medios.",
      "Aangepast: boven 1 worden de middentonen lichter.", "Anpassad: över 1 gör mellantonerna ljusare.",
      "Tilpasset: over 1 gør mellemtonerne lysere.", "Egyéni: 1 felett világosítja a középtónusokat.",
      "Vlastní: nad 1 zesvětlí střední tóny.", "Własny: powyżej 1 rozjaśnia półtony.",
      "Mukautettu: yli 1 vaalentaa keskisävyjä.", "Tilpasset: over 1 gjør mellomtonene lysere.",
      "Свой стиль: больше 1 — светлее средние тона."}},
    {"Custom: darkens the edges of the image.",
     {"Personnalisé : assombrit les bords de l'image.", "Eigene: dunkelt die Bildränder ab.",
      "Personalizzato: scurisce i bordi dell'immagine.", "Personalizado: oscurece los bordes de la imagen.",
      "Aangepast: maakt de randen van het beeld donkerder.", "Anpassad: gör bildens kanter mörkare.",
      "Tilpasset: gør billedets kanter mørkere.", "Egyéni: sötétíti a kép széleit.",
      "Vlastní: ztmaví okraje obrazu.", "Własny: przyciemnia krawędzie obrazu.",
      "Mukautettu: tummentaa kuvan reunoja.", "Tilpasset: gjør kantene av bildet mørkere.",
      "Свой стиль: затемняет края изображения."}},
    {"Custom: old television lines, one row in three.",
     {"Personnalisé : lignes de vieux téléviseur, une sur trois.",
      "Eigene: Linien wie bei alten Fernsehern, jede dritte Zeile.",
      "Personalizzato: linee da vecchio televisore, una riga su tre.",
      "Personalizado: líneas de televisor antiguo, una de cada tres.",
      "Aangepast: lijnen van een oude televisie, één op de drie rijen.",
      "Anpassad: linjer som på en gammal tv, var tredje rad.",
      "Tilpasset: linjer som på et gammelt tv, hver tredje række.",
      "Egyéni: régi televíziók csíkjai, minden harmadik sor.", "Vlastní: řádky staré televize, každý třetí.",
      "Własny: linie jak w starym telewizorze, co trzeci rząd.",
      "Mukautettu: vanhan television juovat, joka kolmas rivi.",
      "Tilpasset: linjer som på en gammel tv, hver tredje rad.",
      "Свой стиль: строки старого телевизора, одна из трёх."}},
    {"The look of this menu and of the FPS counter. Changes at once.",
     {"L'apparence de ce menu et du compteur de FPS. Effet immédiat.",
      "Das Aussehen dieses Menüs und der FPS-Anzeige. Wirkt sofort.",
      "L'aspetto di questo menu e del contatore FPS. Effetto immediato.",
      "El aspecto de este menú y del contador de FPS. Cambia al instante.",
      "Het uiterlijk van dit menu en de FPS-teller. Werkt meteen.",
      "Utseendet på den här menyn och FPS-räknaren. Ändras direkt.",
      "Udseendet af denne menu og FPS-tælleren. Ændres med det samme.",
      "A menü és az FPS-számláló megjelenése. Azonnal változik.",
      "Vzhled této nabídky a počítadla FPS. Změní se ihned.", "Wygląd tego menu i licznika FPS. Zmienia się od razu.",
      "Tämän valikon ja FPS-laskurin ulkoasu. Muuttuu heti.",
      "Utseendet på denne menyen og FPS-telleren. Endres med en gang.",
      "Вид этого меню и счётчика FPS. Меняется сразу."}},
    {"How much of the game the menu covers, 60 to 100 %.",
     {"À quel point le menu masque le jeu, de 60 à 100 %.", "Wie stark das Menü das Spiel verdeckt, 60 bis 100 %.",
      "Quanto il menu copre il gioco, da 60 a 100 %.", "Cuánto tapa el menú el juego, de 60 a 100 %.",
      "Hoe sterk het menu het spel bedekt, 60 tot 100 %.", "Hur mycket menyn täcker spelet, 60 till 100 %.",
      "Hvor meget menuen dækker spillet, 60 til 100 %.", "Mennyire takarja a menü a játékot, 60 és 100 % között.",
      "Jak moc nabídka zakrývá hru, 60 až 100 %.", "Jak mocno menu zasłania grę, od 60 do 100 %.",
      "Kuinka paljon valikko peittää peliä, 60-100 %.", "Hvor mye menyen dekker spillet, 60 til 100 %.",
      "Насколько меню закрывает игру, от 60 до 100 %."}},
    {"The buttons that open and close this menu.",
     {"Les boutons qui ouvrent et ferment ce menu.", "Die Tasten, die dieses Menü öffnen und schließen.",
      "I tasti che aprono e chiudono questo menu.", "Los botones que abren y cierran este menú.",
      "De knoppen die dit menu openen en sluiten.", "Knapparna som öppnar och stänger den här menyn.",
      "Knapperne, der åbner og lukker denne menu.", "A menüt megnyitó és bezáró gombok.",
      "Tlačítka, která otevírají a zavírají tuto nabídku.", "Przyciski, które otwierają i zamykają to menu.",
      "Painikkeet, jotka avaavat ja sulkevat tämän valikon.", "Knappene som åpner og lukker denne menyen.",
      "Кнопки, которые открывают и закрывают это меню."}},
    {"Shows the frame rate in the top left corner while you play.",
     {"Affiche le nombre d'images par seconde en haut à gauche pendant le jeu.",
      "Zeigt beim Spielen die Bildrate oben links an.", "Mostra i fotogrammi al secondo in alto a sinistra mentre giochi.",
      "Muestra los FPS en la esquina superior izquierda mientras juegas.",
      "Toont de beeldsnelheid linksboven tijdens het spelen.", "Visar bildfrekvensen uppe till vänster medan du spelar.",
      "Viser billedhastigheden øverst til venstre, mens du spiller.",
      "Játék közben a bal felső sarokban mutatja a képkockaszámot.", "Při hraní ukazuje snímkovou frekvenci vlevo nahoře.",
      "Pokazuje liczbę klatek w lewym górnym rogu podczas gry.", "Näyttää kuvanopeuden vasemmassa yläkulmassa pelatessa.",
      "Viser bildefrekvensen øverst til venstre mens du spiller.",
      "Показывает частоту кадров в левом верхнем углу во время игры."}},

    // Footer and messages
    {"Save",
     {"Enregistrer", "Speichern", "Salva", "Guardar", "Opslaan", "Spara", "Gem", "Mentés", "Uložit", "Zapisz",
      "Tallenna", "Lagre",
      "Сохранить"}},
    {"Close",
     {"Fermer", "Schließen", "Chiudi", "Cerrar", "Sluiten", "Stäng", "Luk", "Bezárás", "Zavřít", "Zamknij", "Sulje",
      "Lukk",
      "Закрыть"}},
    {"Saved to nfsps.toml",
     {"Enregistré dans nfsps.toml", "In nfsps.toml gespeichert", "Salvato in nfsps.toml", "Guardado en nfsps.toml",
      "Opgeslagen in nfsps.toml", "Sparat i nfsps.toml", "Gemt i nfsps.toml", "Mentve: nfsps.toml",
      "Uloženo do nfsps.toml", "Zapisano w nfsps.toml", "Tallennettu: nfsps.toml", "Lagret i nfsps.toml",
      "Сохранено в nfsps.toml"}},
    {"Save and restart the game",
     {"Enregistrez et relancez le jeu", "Speichern und Spiel neu starten", "Salva e riavvia il gioco",
      "Guarda y reinicia el juego", "Sla op en herstart het spel", "Spara och starta om spelet",
      "Gem, og genstart spillet", "Mentsd el, és indítsd újra a játékot", "Ulož a restartuj hru",
      "Zapisz i uruchom grę ponownie", "Tallenna ja käynnistä peli uudelleen", "Lagre og start spillet på nytt",
      "Сохраните и перезапустите игру"}},
    {"Could not save config",
     {"Échec de l'enregistrement", "Speichern fehlgeschlagen", "Salvataggio non riuscito", "No se pudo guardar",
      "Opslaan mislukt", "Det gick inte att spara", "Kunne ikke gemme", "Nem sikerült menteni", "Uložení se nezdařilo",
      "Nie udało się zapisać", "Tallennus epäonnistui", "Kunne ikke lagre",
      "Не удалось сохранить настройки"}},
    {"Could not change setting",
     {"Modification impossible", "Änderung fehlgeschlagen", "Modifica non riuscita", "No se pudo cambiar",
      "Wijzigen mislukt", "Det gick inte att ändra", "Kunne ikke ændre", "Nem sikerült módosítani",
      "Změna se nezdařila", "Nie udało się zmienić", "Muutos epäonnistui", "Kunne ikke endre",
      "Не удалось изменить настройку"}},
    {"Up/Down: choose   Left/Right: change   L/R: tabs   +: close",
     {"Haut/Bas : choisir   Gauche/Droite : régler   L/R : onglets   + : fermer",
      "Hoch/Runter: wählen   Links/Rechts: ändern   L/R: Seiten   +: schließen",
      "Su/Giù: scegli   Sinistra/Destra: cambia   L/R: schede   +: chiudi",
      "Arriba/Abajo: elegir   Izq./Der.: cambiar   L/R: páginas   +: cerrar",
      "Omhoog/Omlaag: kiezen   Links/Rechts: wijzigen   L/R: tabs   +: sluiten",
      "Upp/Ned: välj   Vänster/Höger: ändra   L/R: flikar   +: stäng",
      "Op/Ned: vælg   Venstre/Højre: skift   L/R: faner   +: luk",
      "Fel/Le: választás   Balra/Jobbra: módosítás   L/R: lapok   +: bezárás",
      "Nahoru/Dolů: výběr   Vlevo/Vpravo: změna   L/R: karty   +: zavřít",
      "Góra/Dół: wybór   Lewo/Prawo: zmiana   L/R: karty   +: zamknij",
      "Ylös/Alas: valitse   Vasen/Oikea: muuta   L/R: välilehdet   +: sulje",
      "Opp/Ned: velg   Venstre/Høyre: endre   L/R: faner   +: lukk",
      "Вверх/вниз: выбор   Влево/вправо: изменить   L/R: вкладки   +: закрыть"}},
    {"Up/Down: choose   L/R: tabs   +: close",
     {"Haut/Bas : choisir   L/R : onglets   + : fermer", "Hoch/Runter: wählen   L/R: Seiten   +: schließen",
      "Su/Giù: scegli   L/R: schede   +: chiudi", "Arriba/Abajo: elegir   L/R: páginas   +: cerrar",
      "Omhoog/Omlaag: kiezen   L/R: tabs   +: sluiten", "Upp/Ned: välj   L/R: flikar   +: stäng",
      "Op/Ned: vælg   L/R: faner   +: luk", "Fel/Le: választás   L/R: lapok   +: bezárás",
      "Nahoru/Dolů: výběr   L/R: karty   +: zavřít", "Góra/Dół: wybór   L/R: karty   +: zamknij",
      "Ylös/Alas: valitse   L/R: välilehdet   +: sulje", "Opp/Ned: velg   L/R: faner   +: lukk",
      "Вверх/вниз: выбор   L/R: вкладки   +: закрыть"}},
    {"No achievements found",
     {"Aucun succès trouvé", "Keine Erfolge gefunden", "Nessun obiettivo trovato", "No se encontraron logros",
      "Geen prestaties gevonden", "Inga prestationer hittades", "Ingen præstationer fundet", "Nincs teljesítmény",
      "Žádné úspěchy nenalezeny", "Nie znaleziono osiągnięć", "Saavutuksia ei löytynyt", "Fant ingen prestasjoner",
      "Достижения не найдены"}},
    {"unlocked",
     {"débloqués", "freigeschaltet", "sbloccati", "desbloqueados", "ontgrendeld", "upplåsta", "låst op", "feloldva",
      "odemčeno", "odblokowane", "avattu", "låst opp",
      "открыто"}},
    {"Unlocked.",
     {"Débloqué.", "Freigeschaltet.", "Sbloccato.", "Desbloqueado.", "Ontgrendeld.", "Upplåst.", "Låst op.",
      "Feloldva.", "Odemčeno.", "Odblokowane.", "Avattu.", "Låst opp.",
      "Открыто."}},
    {"Locked.",
     {"Verrouillé.", "Gesperrt.", "Bloccato.", "Bloqueado.", "Vergrendeld.", "Låst.", "Låst.", "Zárolva.",
      "Zamčeno.", "Zablokowane.", "Lukittu.", "Låst.",
      "Закрыто."}},
};

void AppendUtf8(std::string& out, unsigned code) {
  if (code < 0x80) {
    out += char(code);
  } else {
    out += char(0xC0 | (code >> 6));
    out += char(0x80 | (code & 0x3F));
  }
}

unsigned Upper(unsigned code) {
  if (code >= 'a' && code <= 'z') return code - 32;
  if (code >= 0xE0 && code <= 0xFE && code != 0xF7) return code - 32;
  const bool odd_capitals = (code >= 0x139 && code <= 0x148) || (code >= 0x179 && code <= 0x17E);
  if (odd_capitals) return code % 2 == 0 ? code - 1 : code;
  if (code >= 0x430 && code <= 0x44F) return code - 32;
  if (code == 0x451) return 0x401;
  if (code >= 0x100 && code <= 0x177 && code != 0x131 && code != 0x138 && code != 0x149) return code & ~1u;
  return code;
}

}  // namespace

std::span<const MenuText> MenuTexts() {
  return kTexts;
}

const char* Translate(const char* english) {
  const int language = MenuLanguage();
  std::size_t column = kMenuTranslations;
  if (language == kLatinAmericanSpanish) {
    column = kSpanishColumn;
  }
  for (std::size_t i = 0; i < kMenuTranslations; ++i) {
    if (kGameLanguages[i] == language) column = i;
  }
  if (column == kMenuTranslations) {
    return english;
  }
  for (const MenuText& text : kTexts) {
    if (std::string_view(text.english) == english) {
      return text.translated[column] ? text.translated[column] : english;
    }
  }
  return english;
}

std::string UpperCase(std::string_view text) {
  std::string upper;
  for (std::size_t i = 0; i < text.size(); ++i) {
    unsigned code = static_cast<unsigned char>(text[i]);
    if ((code & 0xE0) == 0xC0 && i + 1 < text.size()) {
      code = (code & 0x1F) << 6 | (static_cast<unsigned char>(text[++i]) & 0x3F);
    } else if (code >= 0x80) {
      upper += text[i];  // longer sequences have no capitals here
      continue;
    }
    if (code == 0xDF) {
      upper += "SS";
    } else {
      AppendUtf8(upper, Upper(code));
    }
  }
  return upper;
}

}  // namespace nfsps
