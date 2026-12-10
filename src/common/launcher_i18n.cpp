#include "launcher_i18n.h"

#include <cstdio>
#include <cstring>

#ifndef RECOMP_UI_LANGUAGE
#define RECOMP_UI_LANGUAGE "en"
#endif

struct LauncherI18nEntry {
    const char* english;
    const char* localized;
};

static const LauncherI18nEntry kItalian[] = {
    {"Settings", "Impostazioni"},
    {"Manual", "Manuale"},
    {"MANUAL", "MANUALE"},
    {"or", "oppure"},
    {"Reset everything?", "Ripristinare tutto?"},
    {"Yes, reset", "Si', ripristina"},
    {"Cancel", "Annulla"},
    {"Drop a file here", "Trascina qui un file"},
    {"Mods", "Mod"},
    {"Assist Tools", "Strumenti"},
    {"Credits", "Crediti"},
    {"< Back", "< Indietro"},
    {"Set player name", "Imposta nome giocatore"},
    {"Install", "Installa"},
    {"Install Mod Package", "Installa pacchetto mod"},
    {"Package installed. Changes apply when you press PLAY.",
     "Pacchetto installato. Le modifiche si applicano premendo GIOCA."},
    {"Disable all", "Disabilita tutto"},
    {"Enable all", "Abilita tutto"},
    {"Select a verified game file first", "Prima scegli un file del gioco riconosciuto"},
    {"No %s loaded", "Nessun %s"},
    {"(none)", "(nessuno)"},
    {"%s verified", "%s verificato"},
    {"%s not recognized", "%s non riconosciuto"},
    {"DISK", "disco"},
    {"MOUSE & KEYBOARD", "MOUSE E TASTIERA"},
    {"Mouse sensitivity", "Sensibilita' del mouse"},
    {"Capture mouse on start", "Cattura il mouse all'avvio"},
    {"Left and right buttons are the Amiga mouse buttons. "
     "Click in the game window to capture the pointer; the middle button or F12 releases it. "
     "Unbound keys go straight to the Amiga keyboard; a gamepad's left stick moves the pointer.",
     "I tasti sinistro e destro sono quelli del mouse dell'Amiga. "
     "Clicca nella finestra del gioco per catturare il puntatore; il tasto centrale o F12 lo liberano. "
     "I tasti non associati vanno alla tastiera dell'Amiga; lo stick sinistro del joypad muove il puntatore."},
    {"Keys and gamepad...", "Tasti e joypad..."},
    {"AMIGA", "AMIGA"},
    {"Amiga model", "Modello Amiga"},
    {"A500 (original)", "A500 (originale)"},
    {"A4000 (smooth)", "A4000 (fluido)"},
    {"Scanlines", "Scanline"},
    {"Aspect ratio", "Rapporto d'aspetto"},
    {"Screen format", "Formato schermo"},
    {"4:3 (Original)", "4:3 (originale)"},
    {"16:9 (Widescreen)", "16:9 (largo)"},
    {"Widescreen shows more of the level at the sides.\nAdaptive picks 16:9 on a wide monitor and 4:3 on a 4:3 one.",
     "Il formato largo mostra piu' livello ai lati.\nAdattivo sceglie 16:9 su un monitor largo e 4:3 su uno 4:3."},
    {"Widescreen shows more of the level at the sides.", "Il formato largo mostra piu' livello ai lati."},
    {"PAL (4:3)", "PAL (4:3)"},
    {"NTSC (4:3)", "NTSC (4:3)"},
    {"Square pixels", "Pixel quadrati"},
    {"Joystick up", "Joystick su"},
    {"Joystick down", "Joystick giu'"},
    {"Joystick left", "Joystick sinistra"},
    {"Joystick right", "Joystick destra"},
    {"Joystick fire", "Joystick fuoco"},
    {"Mouse left button", "Tasto sinistro del mouse"},
    {"Mouse right button", "Tasto destro del mouse"},
    {"Space", "Spazio"},
    {"Return", "Invio"},
    {"Backspace", "Backspace"},
    {"Escape", "Esc"},
    {"Create Italian Amiga disks (ADF + WHDLoad)", "Crea i dischi Amiga in italiano (ADF + WHDLoad)"},
    {"Builds the Italian floppy (ADF, any Amiga with 1 MB) and the WHDLoad install "
     "from the selected disk, in the \"Amiga ITA\" folder next to the program.",
     "Dal disco scelto crea il floppy in italiano (ADF, ogni Amiga con 1 MB) e "
     "l'installazione WHDLoad, nella cartella \"Amiga ITA\" accanto al programma."},
    {"Enable every mod feature", "Abilita tutte le funzioni mod"},
    {"Disable every installed mod feature", "Disabilita tutte le funzioni mod installate"},
    {"Search features, groups, packages...", "Cerca funzioni, gruppi, pacchetti..."},
    {"General", "Generale"},
    {"No matching features.", "Nessuna funzione corrispondente."},
    {"No mod features installed.", "Nessuna funzione mod installata."},
    {"Disable", "Disabilita"},
    {"Enable", "Abilita"},
    {"From", "Da"},
    {"Source: ", "Origine: "},
    {"Project page", "Pagina progetto"},
    {"3D camera controls", "Controlli camera 3D"},
    {"This mod adds live camera input. Review the current right-stick and keyboard bindings before playing.",
     "Questa mod aggiunge input camera in tempo reale. Controlla i binding dello stick destro e della tastiera prima di giocare."},
    {"Enable this feature to expose its camera bindings on the Controller page.",
     "Abilita questa funzione per mostrare i binding camera nella pagina Controller."},
    {"Review Camera Bindings", "Controlla binding camera"},
    {"Files", "File"},
    {"(optional)", "(facoltativo)"},
    {"Not selected", "Non selezionato"},
    {"Change folder", "Cambia cartella"},
    {"Change file", "Cambia file"},
    {"Select folder", "Seleziona cartella"},
    {"Select file", "Seleziona file"},
    {"Configuration", "Configurazione"},
    {"Install or select a feature to configure it.",
     "Installa o seleziona una funzione da configurare."},
    {"Skip launcher on boot", "Salta launcher all'avvio"},
    {"Restore Defaults", "Ripristina predefiniti"},
    {"Host Lobby", "Ospita lobby"},
    {"Network Settings", "Impostazioni rete"},
    {"Refresh", "Aggiorna"},
    {"Join Direct", "Connessione diretta"},
    {"Automatch", "Partita rapida"},
    {"Queued", "In coda"},
    {"Actions##np_footer", "Azioni##np_footer"},
    {"Browse For", "Sfoglia"},
    {"Browse", "Sfoglia"},
    {"New", "Nuova"},
    {"Configure", "Configura"},
    {"Enabled", "Abilitata"},
    {"connected", "connessa"},
    {"not assigned", "non assegnata"},
    {"PLAY", "GIOCA"},
    {"Disc", "disco"},
    {"ROM", "ROM"},
    {"Memory Card", "Memory card"},
    {"Serial", "Seriale"},
    {"Region", "Regione"},
    {"ISO header", "Header ISO"},
    {"File", "File"},
    {"Tracks", "Tracce"},
    {"OK", "OK"},
    {"Mismatch", "Non corrisponde"},
    {"Disc Selection", "Selezione disco"},
    {"No disc selected", "Nessun disco selezionato"},
    {"Disc verified", "Disco verificato"},
    {"Disc verified (warnings)", "Disco verificato (avvisi)"},
    {"Disc verification failed", "Verifica disco fallita"},
    {"Disc not recognized", "Disco non riconosciuto"},
    {"Skip (Play Unpatched)", "Salta (gioca senza patch)"},
    {"Patch ROM", "Applica patch ROM"},
    {"Insert...", "Inserisci..."},
    {"Browse save...", "Sfoglia salvataggio..."},
    {"None", "Nessuno"},
    {"Keyboard + Mouse", "Tastiera + mouse"},
    {"Keyboard", "Tastiera"},
    {"Controller", "Controller"},
    {"(disconnected)", "(disconnesso)"},
    {"(no gamepad connected)", "(nessun gamepad connesso)"},
    {"PLAYER", "GIOCATORE"},
    {"NETPLAY", "NETPLAY"},
    {"CONTROLLER", "CONTROLLER"},
    {"CONTROLLER - PLAYER", "CONTROLLER - GIOCATORE"},
    {"Input source", "Sorgente input"},
    {"Rename Gamepad", "Rinomina gamepad"},
    {"Delete Gamepad", "Elimina gamepad"},
    {"Display name for this gamepad:", "Nome visualizzato per questo gamepad:"},
    {"Cancel", "Annulla"},
    {"Deadzone", "Zona morta"},
    {"DISPLAY", "VIDEO"},
    {"AUDIO", "AUDIO"},
    {"HOTKEYS", "TASTI RAPIDI"},
    {"SYSTEM", "SISTEMA"},
    {"INPUT", "INPUT"},
    {"ONLINE", "ONLINE"},
    {"CREDITS", "CREDITI"},
    {"ASSIST TOOLS / CHEATS", "STRUMENTI / CHEAT"},
    {"MOUSE", "MOUSE"},
    {"SAVES", "SALVATAGGI"},
    {"LOCALIZATION", "LOCALIZZAZIONE"},
    {"SOLAR SENSOR", "SENSORE SOLARE"},
    {"ROM PATCH", "PATCH ROM"},
    {"Window scale", "Scala finestra"},
    {"Window size", "Dimensione finestra"},
    {"Fullscreen", "Schermo intero"},
    {"Screen layout", "Layout schermo"},
    {"Integer scaling", "Scala intera"},
    {"Scaling filter", "Filtro scala"},
    {"Linear filtering", "Filtro lineare"},
    {"Texture filtering", "Filtro texture"},
    {"Affine background smoothing", "Smussatura fondali affine"},
    {"Shader", "Shader"},
    {"Custom", "Personalizzato"},
    {"Folder", "Cartella"},
    {"Renderer", "Renderer"},
    {"Supersampling", "Supersampling"},
    {"Internal resolution", "Risoluzione interna"},
    {"Native", "Nativa"},
    {"Match display", "Come lo schermo"},
    {"Antialiasing", "Antialiasing"},
    {"FMV filtering", "Filtro FMV"},
    {"Nearest", "Nearest"},
    {"Bilinear", "Bilineare"},
    {"Sharp", "Nitido"},
    {"Bicubic", "Bicubico"},
    {"Perspective textures", "Texture prospettiche"},
    {"Screen model", "Modello schermo"},
    {"Frame interpolation", "Interpolazione frame"},
    {"Presentation target", "Target presentazione"},
    {"VSync", "VSync"},
    {"Skip FMVs", "Salta FMV"},
    {"Rewind", "Riavvolgimento"},
    {"Rewind buffer", "Buffer riavvolgimento"},
    {"Rewind interval", "Intervallo riavvolgimento"},
    {"HD texture pack", "Pacchetto texture HD"},
    {"HD textures", "Texture HD"},
    {"Sample rate", "Frequenza campionamento"},
    {"Volume", "Volume"},
    {"Output device", "Dispositivo output"},
    {"Language", "Lingua"},
    {"(system default)", "(predefinito di sistema)"},
    {"High-quality SPU", "SPU alta qualita"},
    {"Enable MSU-1 music", "Abilita musica MSU-1"},
    {"BIOS", "BIOS"},
    {"Retail GBA BIOS required", "BIOS GBA retail richiesto"},
    {"Use OpenBIOS", "Usa OpenBIOS"},
    {"Clear", "Cancella"},
    {"Edit", "Modifica"},
    {"Edit##cc", "Modifica##cc"},
    {"Save", "Salva"},
    {"Save##cc", "Salva##cc"},
    {"Browse...", "Sfoglia..."},
    {"Cancel##cc", "Annulla##cc"},
    {"Optimize FMV Playback", "Ottimizza riproduzione FMV"},
    {"Features", "Funzioni"},
    {"Installed packages", "Pacchetti installati"},
    {"Player name", "Nome giocatore"},
    {"console default", "predefinito console"},
    {"Off", "Disattivato"},
    {"On", "Attivato"},
    {"Borderless", "Senza bordi"},
    {"Exclusive", "Esclusivo"},
    {"Default", "Predefinito"},
    {"Native", "Nativo"},
    {"Adaptive", "Adattivo"},
    {"Display refresh", "Frequenza schermo"},
    {"Software", "Software"},
    {"OpenGL", "OpenGL"},
    {"Reset", "Reset"},
    {"Pause", "Pausa"},
    {"Pause (dimmed)", "Pausa (scurita)"},
    {"Fast-forward", "Avanzamento rapido"},
    {"Window bigger", "Finestra piu grande"},
    {"Window smaller", "Finestra piu piccola"},
    {"Volume up", "Alza volume"},
    {"Volume down", "Abbassa volume"},
    {"FPS readout", "Indicatore FPS"},
    {"Toggle renderer", "Cambia renderer"},
    {"Save states menu", "Menu stati salvataggio"},
    {"Open launcher", "Apri launcher"},
    {"RESUME", "RIPRENDI"},
    {"QUIT GAME", "ESCI DAL GIOCO"},
    {"(unbound)", "(non assegnato)"},
    {"[ press... ]", "[ premi... ]"},
    {"Enable Assist Tools / Cheats", "Abilita strumenti / cheat"},
    {"FAST-FORWARD SPEED", "VELOCITA AVANZAMENTO"},
    {"Enable ROM patch", "Abilita patch ROM"},
    {"No patch selected", "Nessuna patch selezionata"},
};

static const char* lookup(const LauncherI18nEntry* entries, int count,
                          const char* english) {
    if (!english) return "";
    for (int i = 0; i < count; ++i) {
        if (std::strcmp(entries[i].english, english) == 0)
            return entries[i].localized;
    }
    return english;
}

static char s_language[16];
static char s_host_language[16];
static const char* const* s_host_pairs;

void launcher_i18n_set_host_table(const char* code, const char* const* pairs) {
    std::snprintf(s_host_language, sizeof(s_host_language), "%s", code ? code : "");
    s_host_pairs = pairs;
}

static const char* host_lookup(const char* language, const char* english) {
    if (!s_host_pairs || !english || std::strncmp(language, s_host_language, 2) != 0) return nullptr;
    for (int i = 0; s_host_pairs[i] && s_host_pairs[i + 1]; i += 2)
        if (std::strcmp(s_host_pairs[i], english) == 0) return s_host_pairs[i + 1];
    return nullptr;
}

void launcher_i18n_set_language(const char* code) {
    std::snprintf(s_language, sizeof(s_language), "%s", code ? code : "");
}

const char* launcher_i18n_language(void) {
    return s_language[0] ? s_language : RECOMP_UI_LANGUAGE;
}

const char* launcher_i18n_text(const char* english) {
    const char* language = launcher_i18n_language();
    if (!language || language[0] == '\0' ||
        std::strcmp(language, "en") == 0 ||
        std::strcmp(language, "en-US") == 0) {
        return english ? english : "";
    }
    if (const char* h = host_lookup(language, english)) return h;
    if (std::strcmp(language, "it") == 0 ||
        std::strcmp(language, "it-IT") == 0) {
        return lookup(kItalian, (int)(sizeof(kItalian) / sizeof(kItalian[0])),
                      english);
    }
    return english ? english : "";
}
