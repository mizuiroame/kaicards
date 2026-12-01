"""Writes data/lang_es.txt (neutral Latin American Spanish) from the pairs below, in
the order lang_check.py's template lists the texts. Run it after adding texts,
then python tools/lang_check.py data/lang_es.txt.
"""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent

PAIRS = {
    "[^v] Scroll  [<>] Year  [L][R] Range  [X] All decks or this one  [ZL][ZR] Tabs  [+] Menu": "[^v] Desplazar  [<>] Año  [L][R] Rango  [X] Todos los mazos o este  [ZL][ZR] Pestañas  [+] Menú",
    "All": "Todo",
    "1 year": "1 año",
    "3 months": "3 meses",
    "1 month": "1 mes",
    "Total: %d": "Total: %d",
    "Added": "Añadidas",
    "Average: %d%%. Remembered now: %d.": "Promedio: %d%%. Recordadas ahora: %d.",
    "Retrievability": "Recuperabilidad",
    "Difficulty": "Dificultad",
    "Stability": "Estabilidad",
    "Intervals": "Intervalos",
    "Ease": "Facilidad",
    "Median: %d%%": "Mediana: %d%%",
    "Average: %d days": "Promedio: %d días",
    "Correct, and all": "Correctas, y todas",
    "Hours": "Horas",
    "Again, Hard, Good, Easy": "Otra vez, Difícil, Bien, Fácil",
    "Answer buttons": "Botones de respuesta",
    "Reviews remembered, of those asked": "Repasos recordados, de los preguntados",
    "True retention": "Retención real",
    "All time": "Todo",
    "Last year": "Último año",
    "Last month": "Último mes",
    "Last week": "Última semana",
    "Yesterday": "Ayer",
    "%d reviews in %s. Days studied: %d of %d. A day: %d.": "%d repasos en %s. Días estudiados: %d de %d. Por día: %d.",
    "Reviews": "Repasos",
    "Filtered": "Filtradas",
    "Relearning": "Reaprendiendo",
    "%d days ago": "Hace %d días",
    "In %d days": "En %d días",
    "Total: %d. Tomorrow: %d.": "Total: %d. Mañana: %d.",
    "Days in a row: %d (the most: %d)": "Días seguidos: %d (récord: %d)",
    "Calendar": "Calendario",
    "Dec": "Dic",
    "Nov": "Nov",
    "Oct": "Oct",
    "Sep": "Sep",
    "Aug": "Ago",
    "Jul": "Jul",
    "Jun": "Jun",
    "May": "May",
    "Apr": "Abr",
    "Mar": "Mar",
    "Feb": "Feb",
    "Jan": "Ene",
    "Learning: %d. Reviews: %d. Relearning: %d. Filtered: %d.": "Aprendiendo: %d. Repasos: %d. Reaprendiendo: %d. Filtradas: %d.",
    "%d h %d min": "%d h %d min",
    "%d min": "%d min",
    "The stats couldn't be read.": "No se pudieron leer las estadísticas.",
    "%d cards": "%d tarjetas",
    "%d cards in %d minutes. Again: %d. Correct: %d%%.": "%d tarjetas en %d minutos. Otra vez: %d. Correctas: %d%%.",
    "(buried)": "(enterrada)",
    "(each card keeps its deck)": "(cada tarjeta queda en su mazo)",
    "(suspended)": "(suspendida)",
    "(The card goes on; it's too long to show whole.)": "(La tarjeta sigue; es demasiado larga para mostrarla entera.)",
    "1 card": "1 tarjeta",
    "12-hour": "12 horas",
    "24-hour": "24 horas",
    "[-] Import  [Y] Add  [ZL][ZR] Tabs  [+] Menu": "[-] Importar  [Y] Añadir  [ZL][ZR] Pestañas  [+] Menú",
    "[<>] Change  [A] Choose  [B] Back": "[<>] Cambiar  [A] Elegir  [B] Atrás",
    "[<>] Change  [A] Choose  [B] Close": "[<>] Cambiar  [A] Elegir  [B] Cerrar",
    "[<>] Choose  [A] Answer  [ZL][L][R][ZR] Again to Easy  [-] Undo  [+] Menu":
        "[<>] Elegir  [A] Responder  [ZL][L][R][ZR] De Otra vez a Fácil  [-] Deshacer  [+] Menú",
    "[<>] Choose  [A] Answer  [ZL][L][R][ZR] Again to Easy  [Y] Replay  [-] Undo  [+] Menu":
        "[<>] Elegir  [A] Responder  [ZL][L][R][ZR] De Otra vez a Fácil  [Y] Repetir audio  [-] Deshacer  [+] Menú",
    "[A] Choose  [B] Back": "[A] Elegir  [B] Atrás",
    "[A] Choose  [B] Cancel": "[A] Elegir  [B] Cancelar",
    "[A] Choose  [B] Cancel  [+] Exit": "[A] Elegir  [B] Cancelar  [+] Salir",
    "[A] Choose  [B] Close  [+] Exit": "[A] Elegir  [B] Cerrar  [+] Salir",
    "[A] Flip  [<>] Previous and next  [X] Edit  [Y] Replay  [B] Back":
        "[A] Voltear  [<>] Anterior y siguiente  [X] Editar  [Y] Repetir audio  [B] Atrás",
    "[A] Import  [Y] Look again  [B] Close": "[A] Importar  [Y] Buscar de nuevo  [B] Cerrar",
    "[A] Open  [B] Close": "[A] Abrir  [B] Cerrar",
    "[A] Open  [X] Options  [Y] Add  [-] Import  [ZL][ZR] Tabs  [+] Menu":
        "[A] Abrir  [X] Opciones  [Y] Añadir  [-] Importar  [ZL][ZR] Pestañas  [+] Menú",
    "[A] Preview  [X] Edit  [Y] Search  [-] Suspend  [ZL][ZR] Tabs  [+] Menu":
        "[A] Vista previa  [X] Editar  [Y] Buscar  [-] Suspender  [ZL][ZR] Pestañas  [+] Menú",
    "[A] Show answer  [-] Undo  [B] Back  [+] Menu": "[A] Mostrar respuesta  [-] Deshacer  [B] Atrás  [+] Menú",
    "[A] Show answer  [X] Type the answer  [-] Undo  [B] Back  [+] Menu":
        "[A] Mostrar respuesta  [X] Escribir la respuesta  [-] Deshacer  [B] Atrás  [+] Menú",
    "[A] Study now  [X] Options  [Y] Add  [B] Back  [+] Menu":
        "[A] Estudiar ahora  [X] Opciones  [Y] Añadir  [B] Atrás  [+] Menú",
    "[A] Type  [X] Add  [B] Close": "[A] Escribir  [X] Añadir  [B] Cerrar",
    "[A] Type  [X] Save  [B] Close": "[A] Escribir  [X] Guardar  [B] Cerrar",
    "[B] Back": "[B] Atrás",
    "[B] Back  [-] Undo  [+] Menu": "[B] Atrás  [-] Deshacer  [+] Menú",
    "[X] Options  [Y] Add  [B] Back  [+] Menu": "[X] Opciones  [Y] Añadir  [B] Atrás  [+] Menú",
    "[Y] Look again  [B] Close": "[Y] Buscar de nuevo  [B] Cerrar",
    "[Y] Search  [ZL][ZR] Tabs  [+] Menu": "[Y] Buscar  [ZL][ZR] Pestañas  [+] Menú",
    "A card you're learning comes back at %s.": "Una tarjeta que estás aprendiendo vuelve a las %s.",
    "A card's sounds play when it shows, or only with Y.":
        "Los sonidos de una tarjeta suenan al mostrarla, o solo con Y.",
    "A flashcard app for Switch 2 homebrew, by Mizuiro, that studies Anki's decks: import .apkg and .colpkg files, "
    "review with FSRS or SM-2, add and edit notes. Free software under the GNU AGPL 3.0.":
        "Una app de tarjetas para homebrew de Switch 2, de Mizuiro, que estudia mazos de Anki: importa archivos .apkg "
        "y .colpkg, repasa con FSRS o SM-2, añade y edita notas. Software libre bajo la GNU AGPL 3.0.",
    "A lapse's interval: the last one times this.": "El intervalo tras un olvido: el anterior multiplicado por esto.",
    "A leech is tagged \"leech\"; it can also be suspended.":
        "Una sanguijuela se etiqueta \"leech\"; también se puede suspender.",
    "A new day starts at": "Un día nuevo empieza a las",
    "A note's other new cards wait until tomorrow once one is studied.":
        "Las otras tarjetas nuevas de una nota esperan hasta mañana cuando se estudia una.",
    "A note's other reviews wait until tomorrow once one is studied.":
        "Los otros repasos de una nota esperan hasta mañana cuando se estudia uno.",
    "A picture of yours behind the deck list: put JPEG or PNG files in KaiCards' Backgrounds folder.":
        "Una imagen tuya detrás de la lista de mazos: pon archivos JPEG o PNG en la carpeta Backgrounds de KaiCards.",
    "About": "Acerca de",
    "Accent color": "Color de acento",
    "Add": "Añadir",
    "Add a note": "Añadir una nota",
    "Added (%d cards).": "Añadida (%d tarjetas).",
    "Added (1 card).": "Añadida (1 tarjeta).",
    "Again": "Otra vez",
    "All decks": "Todos los mazos",
    "Amber": "Ámbar",
    "Answer": "Respuesta",
    "Answer undone.": "Respuesta deshecha.",
    "Back": "Atrás",
    "Note": "Nota",
    "Background": "Fondo",
    "Background blur": "Desenfoque del fondo",
    "Blue": "Azul",
    "Browse": "Explorar",
    "Bury new siblings": "Enterrar nuevas hermanas",
    "Bury review siblings": "Enterrar repasos hermanos",
    "Bury the card until tomorrow": "Enterrar la tarjeta hasta mañana",
    "Burying": "Enterrar",
    "Cancel": "Cancelar",
    "Card": "Tarjeta",
    "Card buried until tomorrow.": "Tarjeta enterrada hasta mañana.",
    "Card colors": "Colores de las tarjetas",
    "Card suspended.": "Tarjeta suspendida.",
    "Card text size": "Tamaño del texto",
    "Card unsuspended.": "Tarjeta reactivada.",
    "Cards": "Tarjetas",
    "Cards left": "Tarjetas restantes",
    "Cards studied before this hour count for the day before, as in Anki (4 a.m.).":
        "Las tarjetas estudiadas antes de esta hora cuentan para el día anterior, como en Anki (4 a. m.).",
    "Cards studied now: %d.": "Tarjetas estudiadas ahora: %d.",
    "Clock": "Reloj",
    "Collection: SQLite (public domain). Decks: Zstandard (BSD), Jansson (MIT) and libwebp (BSD). Sounds: dr_mp3, dr_wav and "
    "stb_vorbis (public domain). Text: Noto Sans (SIL OFL 1.1) and the console's fonts. Also libnx, libounce and Mesa.":
        "Colección: SQLite (dominio público). Mazos: Zstandard (BSD), Jansson (MIT) y libwebp (BSD). Sonidos: dr_mp3, dr_wav y "
        "stb_vorbis (dominio público). Texto: Noto Sans (SIL OFL 1.1) y las fuentes de la consola. También libnx, "
        "libounce y Mesa.",
    "Congratulations! You have finished this deck for now.": "¡Felicidades! Terminaste este mazo por ahora.",
    "Copy Anki decks (.apkg, .colpkg) to %s: KaiDrop does it from your PC.":
        "Copia mazos de Anki (.apkg, .colpkg) a %s: KaiDrop lo hace desde tu PC.",
    "Create a deck": "Crear un mazo",
    "Cyan": "Cian",
    "Daily limits": "Límites diarios",
    "Days a card waits, at most.": "Días que una tarjeta espera, como máximo.",
    "Days for a new card answered Easy.": "Días para una tarjeta nueva respondida Fácil.",
    "Days until a card that graduated comes back.": "Días hasta que vuelve una tarjeta que se graduó.",
    "Days, at least, after a lapse.": "Días, como mínimo, tras un olvido.",
    "Deck": "Mazo",
    "Deck deleted.": "Mazo borrado.",
    "Deck options": "Opciones del mazo",
    "Deck's new name": "Nuevo nombre del mazo",
    "Decks": "Mazos",
    "Decks with the same preset share these options. A chooses another, or makes a new one.":
        "Los mazos con el mismo preajuste comparten estas opciones. A elige otro o crea uno nuevo.",
    "Default": "Predeterminados",
    "Delays before a new card graduates, as \"1m 10m\" (s, m, h, d). A types them.":
        "Esperas antes de que una tarjeta nueva se gradúe, como \"1m 10m\" (s, m, h, d). A las escribe.",
    "Delays for a forgotten card before it's a review again. A types them.":
        "Esperas de una tarjeta olvidada antes de volver a repaso. A las escribe.",
    "Delete": "Borrar",
    "Delete \"%s\", its subdecks and all their cards?": "¿Borrar \"%s\", sus submazos y todas sus tarjetas?",
    "Delete the deck": "Borrar el mazo",
    "Delete the note": "Borrar la nota",
    "Delete this note and all its cards?": "¿Borrar esta nota y todas sus tarjetas?",
    "Desired retention": "Retención deseada",
    "Display": "Pantalla",
    "Due": "Pendientes",
    "Due date": "Fecha",
    "Easy": "Fácil",
    "Easy bonus": "Bonificación de Fácil",
    "Easy interval": "Intervalo Fácil",
    "Edit note": "Editar nota",
    "Edit the note": "Editar la nota",
    "Every review interval times this.": "Cada intervalo de repaso multiplicado por esto.",
    "Exit": "Salir",
    "Exit KaiCards": "Salir de KaiCards",
    "Exit KaiCards?": "¿Salir de KaiCards?",
    "Flag removed.": "Bandera quitada.",
    "Flag the card": "Marcar la tarjeta con bandera",
    "Flagged.": "Marcada con bandera.",
    "Forgotten cards: relearning steps and leeches.": "Tarjetas olvidadas: pasos de reaprendizaje y sanguijuelas.",
    "FSRS": "FSRS",
    "FSRS learns how well you remember each card; SM-2 is Anki's older one, by ease.":
        "FSRS aprende qué tan bien recuerdas cada tarjeta; SM-2 es el anterior de Anki, por facilidad.",
    "FSRS or SM-2, and their settings.": "FSRS o SM-2, y sus ajustes.",
    "FSRS parameters": "Parámetros de FSRS",
    "Good": "Bien",
    "Graduating interval": "Intervalo de graduación",
    "Hard": "Difícil",
    "Hard interval": "Intervalo Difícil",
    "Hard's interval: the last one times this.": "El intervalo de Difícil: el anterior multiplicado por esto.",
    "Hidden": "Oculto",
    "High": "Alto",
    "How cards are shown while studying.": "Cómo se muestran las tarjetas al estudiar.",
    "How likely you'll remember a card when it comes back. Higher: more reviews.":
        "La probabilidad de recordar una tarjeta cuando vuelve. Más alta: más repasos.",
    "How many new cards and reviews a day.": "Cuántas tarjetas nuevas y repasos al día.",
    "How much longer Easy's interval is than Good's.": "Cuánto más largo es el intervalo de Fácil que el de Bien.",
    "How soft the picture behind is.": "Qué tan suave se ve la imagen de fondo.",
    "Import a deck": "Importar un mazo",
    "Import cancelled.": "Importación cancelada.",
    "imported": "importado",
    "Imported %d notes (%d cards) and %d pictures and sounds.":
        "Se importaron %d notas (%d tarjetas) y %d imágenes y sonidos.",
    "Importing...": "Importando...",
    "In order": "En orden",
    "Interval modifier": "Modificador de intervalo",
    "KaiCards uses FSRS-6's defaults, or the ones a deck brought from Anki.":
        "KaiCards usa los valores predeterminados de FSRS-6, o los que trajo un mazo de Anki.",
    "KaiCards' language. Decks keep their own.": "El idioma de KaiCards. Los mazos conservan el suyo.",
    "Keep the SD card in until it's done.": "No saques la tarjeta SD hasta que termine.",
    "Language": "Idioma",
    "Language, colors, clock and background.": "Idioma, colores, reloj y fondo.",
    "Lapses": "Olvidos",
    "Lapses before a card is a leech (0: never).": "Olvidos antes de que una tarjeta sea sanguijuela (0: nunca).",
    "Learn": "Aprender",
    "Learning": "Aprendiendo",
    "Learning steps": "Pasos de aprendizaje",
    "Learning steps and the first intervals.": "Pasos de aprendizaje y los primeros intervalos.",
    "Leave": "Salir",
    "Leave without saving what you typed?": "¿Salir sin guardar lo que escribiste?",
    "Leech action": "Acción con sanguijuelas",
    "Leech threshold": "Umbral de sanguijuela",
    "Low": "Bajo",
    "Made by": "Hecho por",
    "Makes cards' text and pictures larger or smaller.": "Agranda o achica el texto y las imágenes de las tarjetas.",
    "Mature": "Maduras",
    "Maximum interval": "Intervalo máximo",
    "Maximum reviews a day": "Máximo de repasos al día",
    "Medium": "Medio",
    "Minimum interval": "Intervalo mínimo",
    "New": "Nuevas",
    "New cards": "Tarjetas nuevas",
    "New cards a day": "Tarjetas nuevas al día",
    "New cards and reviews come back tomorrow.": "Las tarjetas nuevas y los repasos vuelven mañana.",
    "New cards in the order they were added, or at random.": "Tarjetas nuevas en el orden en que se añadieron, o al azar.",
    "New cards shown each day, at most (a deck's subdecks count toward it). A types a number.":
        "Tarjetas nuevas que se muestran al día, como máximo (los submazos cuentan). A escribe un número.",
    "New deck's name (\"Parent::Child\" for a subdeck)": "Nombre del mazo nuevo (\"Padre::Hijo\" para un submazo)",
    "New interval": "Nuevo intervalo",
    "New preset's name": "Nombre del preajuste nuevo",
    "New preset...": "Preajuste nuevo...",
    "New, learning and review cards left, at the top.": "Tarjetas nuevas, en aprendizaje y de repaso restantes, arriba.",
    "Next intervals": "Próximos intervalos",
    "Night": "Noche",
    "Night shows cards light on dark, as Anki's night mode; or each deck's own colors.":
        "Noche muestra las tarjetas claras sobre oscuro, como el modo nocturno de Anki; o los colores de cada mazo.",
    "No cards match this search.": "Ninguna tarjeta coincide con esta búsqueda.",
    "No cards yet.": "Todavía no hay tarjetas.",
    "No decks here. Copy .apkg or .colpkg files from Anki (File > Export) to this folder.":
        "No hay mazos aquí. Copia archivos .apkg o .colpkg de Anki (Archivo > Exportar) a esta carpeta.",
    "None": "Ninguno",
    "Not affiliated with Anki's makers, nor with Nintendo. \"Anki\" is their name: KaiCards only reads the "
    "decks it makes, and syncs with a server of yours (network: curl). Add-ons and card scripts (JavaScript) don't run here.":
        "Sin relación con los creadores de Anki, ni con Nintendo. \"Anki\" es su nombre: KaiCards solo lee "
        "los mazos que hace, y sincroniza con un servidor tuyo (red: curl). Los complementos y los scripts de las tarjetas (JavaScript) no funcionan aquí.",
    "Not enough memory to import.": "No hay memoria suficiente para importar.",
    "Note deleted.": "Nota borrada.",
    "Note type": "Tipo de nota",
    "Nothing new: its %d notes were here already.": "Nada nuevo: sus %d notas ya estaban aquí.",
    "Nothing to undo.": "Nada que deshacer.",
    "Off": "No",
    "On": "Sí",
    "Open source (AGPL 3.0)  ·  by Mizuiro": "Código abierto (AGPL 3.0)  ·  de Mizuiro",
    "Options": "Opciones",
    "Order": "Orden",
    "Pink": "Rosa",
    "Play at once": "Al mostrarse",
    "Preset": "Preajuste",
    "Preset's name": "Nombre del preajuste",
    "Preview": "Vista previa",
    "Purple": "Morado",
    "Question": "Pregunta",
    "Random": "Al azar",
    "Red": "Rojo",
    "Relearning steps": "Pasos de reaprendizaje",
    "Remove the flag": "Quitar la bandera",
    "Rename preset": "Renombrar preajuste",
    "Rename the deck": "Renombrar el mazo",
    "Replay": "Repetir",
    "Reviews shown each day, at most. A types a number.": "Repasos que se muestran al día, como máximo. A escribe un número.",
    "Save": "Guardar",
    "Saved.": "Guardada.",
    "Scheduler": "Planificador",
    "Scheduling ported from Anki (AGPL 3.0) and FSRS from fsrs-rs (Open Spaced Repetition, BSD 3-Clause). "
    "Cards drawn by MuPDF (Artifex, AGPL 3.0), with FreeType, HarfBuzz, Gumbo, libjpeg, OpenJPEG and zlib.":
        "Planificación adaptada de Anki (AGPL 3.0) y FSRS de fsrs-rs (Open Spaced Repetition, BSD 3-Clause). "
        "Tarjetas dibujadas con MuPDF (Artifex, AGPL 3.0), con FreeType, HarfBuzz, Gumbo, libjpeg, OpenJPEG y zlib.",
    "Search (words, deck:Name, tag:name, is:due, is:new...)":
        "Buscar (palabras, deck:Nombre, tag:etiqueta, is:due, is:new...)",
    "Settings": "Ajustes",
    "Show answer": "Mostrar respuesta",
    "Show the answer": "Mostrar la respuesta",
    "Show the question": "Mostrar la pregunta",
    "Shown": "Visible",
    "SM-2": "SM-2",
    "Sort field": "Campo de orden",
    "Sounds": "Sonidos",
    "Starting ease": "Facilidad inicial",
    "Stats": "Estadísticas",
    "Steps, as \"1m 10m 1h\"": "Pasos, como \"1m 10m 1h\"",
    "Studied %d cards in %d minutes today.": "Hoy estudiaste %d tarjetas en %d minutos.",
    "Studied 1 card in %d minutes today.": "Hoy estudiaste 1 tarjeta en %d minutos.",
    "Study": "Estudio",
    "Study now": "Estudiar ahora",
    "Suspend": "Suspender",
    "Suspend the card": "Suspender la tarjeta",
    "Suspended": "Suspendidas",
    "Tag only": "Solo etiquetar",
    "Tags": "Etiquetas",
    "Tags, separated by spaces": "Etiquetas, separadas por espacios",
    "That name is taken, or empty.": "Ese nombre ya existe, o está vacío.",
    "That picture can't be read.": "No se puede leer esa imagen.",
    "The answer couldn't be saved.": "No se pudo guardar la respuesta.",
    "The collection couldn't be changed.": "No se pudo cambiar la colección.",
    "The collection couldn't be opened. Is the SD card full or locked?":
        "No se pudo abrir la colección. ¿La tarjeta SD está llena o bloqueada?",
    "The collection couldn't be saved.": "No se pudo guardar la colección.",
    "The color of the chosen row and the buttons.": "El color de la fila elegida y de los botones.",
    "The console's sound couldn't start: cards' sounds won't play.":
        "El sonido de la consola no pudo iniciar: los sonidos de las tarjetas no se oirán.",
    "The deck couldn't be deleted.": "No se pudo borrar el mazo.",
    "The deck couldn't be imported:": "No se pudo importar el mazo:",
    "The deck couldn't be made.": "No se pudo crear el mazo.",
    "The deck couldn't be unpacked (is the SD card full?).": "No se pudo descomprimir el mazo (¿la tarjeta SD está llena?).",
    "The deck's": "Los del mazo",
    "The deck's cards couldn't be read.": "No se pudieron leer las tarjetas del mazo.",
    "The deck's cards couldn't be saved.": "No se pudieron guardar las tarjetas del mazo.",
    "The deck's collection couldn't be opened.": "No se pudo abrir la colección del mazo.",
    "The deck's collection couldn't be read.": "No se pudo leer la colección del mazo.",
    "The deck's decks couldn't be read.": "No se pudieron leer los mazos del archivo.",
    "The deck's media list couldn't be read.": "No se pudo leer la lista de medios del mazo.",
    "The deck's note types couldn't be read.": "No se pudieron leer los tipos de nota del mazo.",
    "The deck's note types couldn't be saved.": "No se pudieron guardar los tipos de nota del mazo.",
    "The deck's notes couldn't be read.": "No se pudieron leer las notas del mazo.",
    "The deck's notes couldn't be saved.": "No se pudieron guardar las notas del mazo.",
    "The deck's pictures and sounds couldn't be copied.": "No se pudieron copiar las imágenes y sonidos del mazo.",
    "The ease a card graduates with.": "La facilidad con la que se gradúa una tarjeta.",
    "The import couldn't start.": "La importación no pudo iniciar.",
    "The note couldn't be saved.": "No se pudo guardar la nota.",
    "The options couldn't be saved.": "No se pudieron guardar las opciones.",
    "The preset's name, for every deck that uses it.": "El nombre del preajuste, para todos los mazos que lo usan.",
    "The time at the top right.": "La hora, arriba a la derecha.",
    "Then import them, or add notes of your own.": "Luego impórtalos, o añade notas propias.",
    "There's no note type to add with.": "No hay ningún tipo de nota para añadir.",
    "This card is a leech: it was forgotten many times (tagged \"leech\").":
        "Esta tarjeta es una sanguijuela: se olvidó muchas veces (etiquetada \"leech\").",
    "This card's note is missing.": "Falta la nota de esta tarjeta.",
    "This card's note type is missing.": "Falta el tipo de nota de esta tarjeta.",
    "This deck can't be studied.": "Este mazo no se puede estudiar.",
    "This deck's options couldn't be read.": "No se pudieron leer las opciones de este mazo.",
    "This file has no Anki collection in it.": "Este archivo no tiene una colección de Anki.",
    "This file isn't an Anki deck (it can't be opened as one).": "Este archivo no es un mazo de Anki (no se puede abrir como tal).",
    "This note is missing.": "Falta esta nota.",
    "This note makes no cards: its first field is empty.": "Esta nota no crea tarjetas: su primer campo está vacío.",
    "This note makes no cards: mark text with {{c1::...}} first.":
        "Esta nota no crea tarjetas: primero marca texto con {{c1::...}}.",
    "This note's type is missing.": "Falta el tipo de esta nota.",
    "Those steps can't be read: use numbers with s, m, h or d, as \"1m 10m\".":
        "No se pueden leer esos pasos: usa números con s, m, h o d, como \"1m 10m\".",
    "To review": "Para repasar",
    "Today": "Hoy",
    "Total": "Total",
    "Type": "Tipo",
    "Type the answer": "Escribe la respuesta",
    "Undo": "Deshacer",
    "Undo the last answer": "Deshacer la última respuesta",
    "Unsuspend the card": "Reactivar la tarjeta",
    "When each answer would bring the card back, over its button.":
        "Cuándo volvería la tarjeta con cada respuesta, sobre su botón.",
    "Whether a note's other cards wait for the next day.": "Si las otras tarjetas de una nota esperan al día siguiente.",
    "With Y only": "Solo con Y",
    "Young": "Jóvenes",
    "This note type has too many fields to edit here.": "Este tipo de nota tiene demasiados campos para editarlo aquí.",
    "The note couldn't be deleted.": "No se pudo borrar la nota.",
    "Saved, with 1 new card.": "Guardada, con 1 tarjeta nueva.",
    "Saved, with %d new cards.": "Guardada, con %d tarjetas nuevas.",
    "The first %d cards": "Las primeras %d tarjetas",
    "%s installed: open KaiCards again":
        "%s instalada: vuelve a abrir KaiCards",
    "%s is out":
        "Salió la %s",
    "%s is out, in Brewstore":
        "Salió la %s, en Brewstore",
    "%s is out: A installs it":
        "Salió la %s: A la instala",
    "%s is out: A looks again":
        "Salió la %s: A busca de nuevo",
    "[B] Cancel":
        "[B] Cancelar",
    "A looks for one now, or installs the one found (checked against GitHub's SHA-256).":
        "A busca ahora, o instala la encontrada (comprobada con el SHA-256 de GitHub).",
    "A note type's fields changed.":
        "Cambiaron los campos de un tipo de nota.",
    "Account":
        "Cuenta",
    "Already in sync.":
        "Ya estaba todo sincronizado.",
    "Already on it.":
        "Ya está en eso.",
    "AnkiWeb only allows Anki's own apps: KaiCards syncs with a server of yours.":
        "AnkiWeb solo permite las apps de Anki: KaiCards sincroniza con un servidor tuyo.",
    "Another device is syncing. Try again in a few minutes.":
        "Otro dispositivo está sincronizando. Prueba de nuevo en unos minutos.",
    "Asks GitHub once a day whether there's a newer KaiCards, and says so.":
        "Pregunta a GitHub una vez al día si hay un KaiCards más nuevo, y te avisa.",
    "Cancelling...":
        "Cancelando...",
    "Cards and reviews: %d sent, %d received":
        "Tarjetas y repasos: %d enviados, %d recibidos",
    "Cards on this console: %d.":
        "Tarjetas en esta consola: %d.",
    "Certificate check":
        "Comprobar certificado",
    "Close KaiCards and open it again to use the new version.":
        "Cierra KaiCards y vuelve a abrirlo para usar la versión nueva.",
    "Connecting...":
        "Conectando...",
    "Couldn't look: A tries again":
        "No se pudo buscar: A reintenta",
    "Credits and licenses":
        "Créditos y licencias",
    "Download from the server":
        "Bajar del servidor",
    "Downloading %s... %d%%":
        "Bajando la %s... %d%%",
    "For https. Off only for a server of yours whose certificate you made yourself.":
        "Para https. Apágalo solo con un servidor tuyo cuyo certificado hiciste tú.",
    "Forgets the server's key. Your cards stay here.":
        "Olvida la clave del servidor. Tus tarjetas se quedan aquí.",
    "GitHub couldn't be reached.":
        "No se pudo conectar con GitHub.",
    "GitHub's answer about the latest version couldn't be used.":
        "La respuesta de GitHub sobre la última versión no se pudo usar.",
    "Its password (it isn't kept)":
        "Su contraseña (no se guarda)",
    "KaiCards %s is installed: it runs from the next start.":
        "KaiCards %s está instalada: se usa la próxima vez que lo abras.",
    "KaiCards %s is out, on its GitHub page.":
        "Salió KaiCards %s, en su página de GitHub.",
    "KaiCards %s is out: Settings > About installs it.":
        "Salió KaiCards %s: Ajustes > Acerca de la instala.",
    "KaiCards %s is out: update it in Brewstore.":
        "Salió KaiCards %s: actualízala en Brewstore.",
    "KaiCards is up to date.":
        "KaiCards está al día.",
    "KaiCards' version, updates, credits and licenses.":
        "La versión de KaiCards, actualizaciones, créditos y licencias.",
    "Look for new versions":
        "Buscar versiones nuevas",
    "Looking...":
        "Buscando...",
    "Never":
        "Nunca",
    "New version":
        "Versión nueva",
    "Not installed: A tries again":
        "No se instaló: A reintenta",
    "Not signed in":
        "Sin iniciar sesión",
    "Nothing answers at the server's address.":
        "Nada responde en la dirección del servidor.",
    "Nothing changes on either side.":
        "Nada cambia en ningún lado.",
    "One of the two must be kept whole, and replaces the other.":
        "Hay que conservar una de las dos colecciones entera, y reemplaza a la otra.",
    "Pictures and sounds couldn't be synced.":
        "No se pudieron sincronizar las imágenes y los sonidos.",
    "Pictures and sounds didn't match: the next sync checks all of them.":
        "Las imágenes y los sonidos no coinciden: la próxima sincronización los revisa todos.",
    "Pictures and sounds: %d sent, %d received":
        "Imágenes y sonidos: %d enviados, %d recibidos",
    "Save or close the note first.":
        "Primero guarda o cierra la nota.",
    "Sending the collection: %d%%":
        "Enviando la colección: %d%%",
    "Sends what you studied here and brings what you studied elsewhere.":
        "Envía lo que estudiaste aquí y trae lo que estudiaste en otros lados.",
    "Server":
        "Servidor",
    "Sign out":
        "Cerrar sesión",
    "Signed in":
        "Sesión iniciada",
    "Signed out. Your cards stay here.":
        "Sesión cerrada. Tus tarjetas se quedan aquí.",
    "Signs in and syncs. The password isn't kept: only the key the server gives for it.":
        "Inicia sesión y sincroniza. La contraseña no se guarda: solo la clave que da el servidor.",
    "Stopped: the cards synced, not all the pictures and sounds.":
        "Detenida: se sincronizaron las tarjetas, no todas las imágenes y sonidos.",
    "Studying here and on your other devices, with a server of yours.":
        "Estudiar aquí y en tus otros dispositivos, con un servidor tuyo.",
    "Sync":
        "Sincronización",
    "Sync at start":
        "Sincronizar al abrir",
    "Sync cancelled: nothing changed here.":
        "Sincronización cancelada: nada cambió aquí.",
    "Sync now":
        "Sincronizar ahora",
    "Synced.":
        "Sincronizado.",
    "Synced: %d sent, %d received.":
        "Sincronizado: %d enviados, %d recibidos.",
    "Syncing...":
        "Sincronizando...",
    "Syncs each time KaiCards opens.":
        "Sincroniza cada vez que se abre KaiCards.",
    "That isn't an address: use http:// or https://, the server and its port.":
        "Eso no es una dirección: usa http:// o https://, el servidor y su puerto.",
    "The answer isn't an Anki sync server's.":
        "La respuesta no es de un servidor de sincronización de Anki.",
    "The changes couldn't be written to the card.":
        "No se pudieron guardar los cambios en la tarjeta SD.",
    "The collection couldn't be copied first: is the SD card full?":
        "No se pudo copiar antes la colección: ¿está llena la tarjeta SD?",
    "The collection couldn't be read.":
        "No se pudo leer la colección.",
    "The collection couldn't be written.":
        "No se pudo escribir la colección.",
    "The collection is too big for the server.":
        "La colección es demasiado grande para el servidor.",
    "The console's clock and the server's differ by more than 5 minutes: set the console's.":
        "El reloj de la consola y el del servidor difieren en más de 5 minutos: ajusta el de la consola.",
    "The download didn't match GitHub's checksum: nothing was changed.":
        "La descarga no coincide con la suma de GitHub: no se cambió nada.",
    "The network can't be used.":
        "No se puede usar la red.",
    "The new version couldn't be downloaded.":
        "No se pudo bajar la versión nueva.",
    "The new version couldn't be written to the card: nothing was changed.":
        "No se pudo guardar la versión nueva en la tarjeta SD: no se cambió nada.",
    "The pictures and sounds didn't sync:":
        "Las imágenes y los sonidos no se sincronizaron:",
    "The secure connection failed.":
        "Falló la conexión segura.",
    "The server didn't answer in time.":
        "El servidor no respondió a tiempo.",
    "The server didn't take the user and password.":
        "El servidor no aceptó el usuario y la contraseña.",
    "The server had an error.":
        "El servidor tuvo un error.",
    "The server now has this console's collection.":
        "El servidor ya tiene la colección de esta consola.",
    "The server refused the collection.":
        "El servidor rechazó la colección.",
    "The server refused to sync.":
        "El servidor no quiso sincronizar.",
    "The server refused what KaiCards sent.":
        "El servidor rechazó lo que envió KaiCards.",
    "The server's address can't be used.":
        "La dirección del servidor no se puede usar.",
    "The server's certificate isn't trusted.":
        "El certificado del servidor no es de confianza.",
    "The server's changes couldn't be put in.":
        "No se pudieron aplicar los cambios del servidor.",
    "The server's collection replaces this console's.":
        "La colección del servidor reemplaza la de esta consola.",
    "The server's name wasn't found.":
        "No se encontró el nombre del servidor.",
    "The server's user":
        "El usuario del servidor",
    "The settings couldn't be written to the card.":
        "No se pudieron guardar los ajustes en la tarjeta SD.",
    "The sync couldn't start.":
        "No se pudo empezar la sincronización.",
    "The sync failed.":
        "Falló la sincronización.",
    "The sync server's: change it in Anki.":
        "La del servidor de sincronización: cámbiala en Anki.",
    "The two collections don't match.":
        "Las dos colecciones no coinciden.",
    "This console and the server can't be joined.":
        "No se pueden combinar esta consola y el servidor.",
    "This console's collection replaces the server's, for all your devices.":
        "La colección de esta consola reemplaza la del servidor, para todos tus dispositivos.",
    "This is %s: A looks now":
        "Esta es la %s: A busca ahora",
    "This server is too old: update Anki on it.":
        "Este servidor es muy viejo: actualiza Anki en él.",
    "Type the server's address and sign in first.":
        "Primero escribe la dirección del servidor e inicia sesión.",
    "Type the server's address first.":
        "Primero escribe la dirección del servidor.",
    "Copy to one side?":
        "¿Copiar a un lado?",
    "The server has no collection yet.":
        "El servidor todavía no tiene una colección.",
    "This console's collection is empty.":
        "La colección de esta consola está vacía.",
    "Up to date":
        "Al día",
    "Update it in Brewstore.":
        "Actualízala en Brewstore.",
    "Upload to the server":
        "Subir al servidor",
    "Which collection to keep?":
        "¿Qué colección conservar?",
    "Who made KaiCards, and its licenses.":
        "Quién hizo KaiCards, y sus licencias.",
    "Without https, your password and cards travel unencrypted: use it only on your own network.":
        "Sin https, tu contraseña y tus tarjetas viajan sin cifrar: úsalo solo en tu propia red.",
    "Your Anki sync server, as http://192.168.1.10:8080":
        "Tu servidor de sincronización de Anki, como http://192.168.1.10:8080",
    "Your own Anki sync server: Anki on a PC has one inside. AnkiWeb doesn't allow other apps.":
        "Tu propio servidor de Anki: Anki para PC trae uno. AnkiWeb no permite otras apps.",
}


def main() -> None:
    lines = ["# KaiCards in Spanish (Latin America). Written by tools/make_lang_es.py.",
             "language = Español (Latinoamérica)", ""]
    for english, spanish in PAIRS.items():
        lines += [english, spanish, ""]
    (ROOT / "data" / "lang_es.txt").write_text("\n".join(lines), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
