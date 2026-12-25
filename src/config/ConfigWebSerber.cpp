#include "ConfigWebServer.hpp"


// ============================================================================
// KONSTRUKTOR
// ============================================================================

ConfigWebServer::ConfigWebServer()
    : server(80),
      startTime(0),
      active(false),
      configChanged(false),
      wifiNetworkCount(0),
      wifiSetupState(WifiSetupState::Idle),
      wifiSetupTime(0),
      restoreOldWifi(false)
{
}


// ============================================================================
// BEGIN
//
// Lädt nur die Konfiguration.
// Der AP/Webserver wird hier noch nicht gestartet.
// ============================================================================

void ConfigWebServer::begin()
{
    load();

    configChanged = false;
}


// ============================================================================
// START
//
// Startet:
// 1. eigenen Access Point
// 2. WLAN-Scan
// 3. Webserver
//
// Der eigene AP ist unabhängig vom Haus-WLAN.
// ============================================================================

void ConfigWebServer::start()
{
    if (active)
        return;


    Serial.println();
    Serial.println(
        "========================================"
    );

    Serial.println(
        " CONFIG WEBSERVER START"
    );

    Serial.println(
        "========================================"
    );


    // -------------------------------------------------------------------------
    // AP + WLAN gleichzeitig
    // -------------------------------------------------------------------------

    WiFi.mode(
        WIFI_AP_STA
    );


    // Solange die Konfiguration offen ist, darf der ESP nicht im Hintergrund
    // nach einem nicht erreichbaren WLAN suchen: Das wechselt ständig den
    // Funkkanal, stört den eigenen AP und lässt den WLAN-Scan fehlschlagen.
    WiFi.setAutoReconnect(false);

    if (WiFi.status() != WL_CONNECTED)
    {
        WiFi.disconnect(false, false);
    }


    wifiSetupState =
        WifiSetupState::Idle;


    // -------------------------------------------------------------------------
    // Eigenes WLAN starten
    // -------------------------------------------------------------------------

    bool apStarted =
        WiFi.softAP(
            "WordClock"
        );


    if (apStarted)
    {
        Serial.println(
            "[CONFIG] Eigener Access Point gestartet"
        );
    }
    else
    {
        Serial.println(
            "[CONFIG] Fehler beim Start des Access Points"
        );
    }


    Serial.print(
        "[CONFIG] Eigene AP-IP: "
    );

    Serial.println(
        WiFi.softAPIP()
    );


    // -------------------------------------------------------------------------
    // WLAN SCAN
    //
    // Der Scan wird bereits beim Start durchgeführt.
    // Dadurch sind die WLANs vorhanden, sobald die Webseite geöffnet wird.
    // -------------------------------------------------------------------------

    scanWifi();


    // -------------------------------------------------------------------------
    // Hauptseite
    // -------------------------------------------------------------------------

    server.on(
        "/",
        HTTP_GET,
        [this]()
        {
            handleRoot();
        }
    );


    // -------------------------------------------------------------------------
    // Uhr speichern
    // -------------------------------------------------------------------------

    server.on(
        "/save",
        HTTP_GET,
        [this]()
        {
            handleSave();
        }
    );


    // -------------------------------------------------------------------------
    // WLAN verbinden
    // -------------------------------------------------------------------------

    server.on(
        "/wifi",
        HTTP_POST,
        [this]()
        {
            handleWifi();
        }
    );


    // Wird von der Warteseite abgefragt
    server.on(
        "/wifistate",
        HTTP_GET,
        [this]()
        {
            handleWifiState();
        }
    );


    // -------------------------------------------------------------------------
    // WLAN erneut scannen
    //
    // Optionaler Button auf der Webseite.
    // Der erste Scan passiert aber automatisch.
    // -------------------------------------------------------------------------

    server.on(
        "/scan",
        HTTP_GET,
        [this]()
        {
            if (!isWifiSetupRunning())
            {
                scanWifi();

                startTime = millis();
            }

            redirectToRoot();
        }
    );


    // -------------------------------------------------------------------------
    // Schließen
    // -------------------------------------------------------------------------

    server.on(
        "/close",
        HTTP_GET,
        [this]()
        {
            handleClose();
        }
    );


    // -------------------------------------------------------------------------
    // Webserver starten
    // -------------------------------------------------------------------------

    server.begin();


    startTime =
        millis();


    active =
        true;


    Serial.println(
        "[CONFIG] Webserver gestartet"
    );


    Serial.print(
        "[CONFIG] Webserver: http://"
    );

    Serial.print(
        WiFi.softAPIP()
    );

    Serial.println(
        "/"
    );
}


// ============================================================================
// HANDLE
// ============================================================================

void ConfigWebServer::handle()
{
    if (!active)
        return;


    // ------------------------------------------------------------------------
    // HTTP-Anfragen bearbeiten
    // ------------------------------------------------------------------------

    server.handleClient();


    // "/close" kann den Server gerade beendet haben
    if (!active)
        return;


    // ------------------------------------------------------------------------
    // Verbindungsaufbau zum neu gewählten WLAN
    // ------------------------------------------------------------------------

    if (isWifiSetupRunning())
    {
        processWifiSetup();

        return;
    }


    // ------------------------------------------------------------------------
    // Timeout prüfen
    // ------------------------------------------------------------------------

    unsigned long elapsed =
        millis() - startTime;


    if (elapsed >= WEB_TIMEOUT_MS)
    {
        Serial.println();
        Serial.println(
            "[CONFIG] ================================"
        );

        Serial.println(
            "[CONFIG] Timeout erreicht"
        );

        Serial.println(
            "[CONFIG] Webserver wird beendet"
        );

        Serial.println(
            "[CONFIG] ================================"
        );


        stop();
    }
}


// ============================================================================
// STOP
// ============================================================================

void ConfigWebServer::stop()
{
    if (!active)
        return;


    server.stop();


    // -------------------------------------------------------------------------
    // AP abschalten
    // -------------------------------------------------------------------------

    WiFi.softAPdisconnect(
        true
    );


    // Im Normalbetrieb nach einem Ausfall wieder selbst verbinden
    WiFi.setAutoReconnect(true);


    active =
        false;


    Serial.println(
        "[CONFIG] Webserver beendet"
    );
}


// ============================================================================
// IS ACTIVE
// ============================================================================

bool ConfigWebServer::isActive()
{
    return active;
}


// ============================================================================
// CONFIG CHANGED
// ============================================================================

bool ConfigWebServer::hasConfigChanged() const
{
    return configChanged;
}


// ============================================================================
// CLEAR CONFIG CHANGED
// ============================================================================

void ConfigWebServer::clearConfigChanged()
{
    configChanged =
        false;
}


// ============================================================================
// LOAD
// ============================================================================

void ConfigWebServer::load()
{
    EEPROM.begin(
        EEPROM_SIZE
    );


    EEPROM.get(
        0,
        config
    );


    // -------------------------------------------------------------------------
    // Gültigkeit prüfen
    // -------------------------------------------------------------------------

    if (
        config.magic != CONFIG_MAGIC ||
        config.version != CONFIG_VERSION
    )
    {
        Serial.println(
            "[CONFIG] Keine gueltige Konfiguration gefunden"
        );


        memset(
            &config,
            0,
            sizeof(config)
        );


        config.magic =
            CONFIG_MAGIC;


        config.version =
            CONFIG_VERSION;


        // ---------------------------------------------------------------------
        // Standardwerte Uhr
        // ---------------------------------------------------------------------

        config.sleepHour =
            23;

        config.sleepMinute =
            0;


        config.wakeupHour =
            6;

        config.wakeupMinute =
            0;


        // ---------------------------------------------------------------------
        // Standard Header
        // ---------------------------------------------------------------------

        config.header1 =
            true;

        config.header2 =
            true;


        // ---------------------------------------------------------------------
        // Kein WLAN
        // ---------------------------------------------------------------------

        config.wifiSSID[0] =
            '\0';


        config.wifiPassword[0] =
            '\0';


        save();
    }
    else
    {
        Serial.println(
            "[CONFIG] Konfiguration geladen"
        );
    }


    // -------------------------------------------------------------------------
    // Ausgabe
    // -------------------------------------------------------------------------

    Serial.printf(
        "[CONFIG] Sleep: %02d:%02d\n",
        config.sleepHour,
        config.sleepMinute
    );


    Serial.printf(
        "[CONFIG] Wake:  %02d:%02d\n",
        config.wakeupHour,
        config.wakeupMinute
    );


    Serial.printf(
        "[CONFIG] Header1: %s\n",
        config.header1
            ? "ON"
            : "OFF"
    );


    Serial.printf(
        "[CONFIG] Header2: %s\n",
        config.header2
            ? "ON"
            : "OFF"
    );


    if (
        strlen(config.wifiSSID) > 0
    )
    {
        Serial.printf(
            "[CONFIG] WLAN: %s\n",
            config.wifiSSID
        );
    }
    else
    {
        Serial.println(
            "[CONFIG] Kein WLAN gespeichert"
        );
    }
}


// ============================================================================
// SAVE
// ============================================================================

void ConfigWebServer::save()
{
    EEPROM.put(
        0,
        config
    );


    EEPROM.commit();


    Serial.println(
        "[CONFIG] Konfiguration gespeichert"
    );
}


// ============================================================================
// ROOT
// ============================================================================

void ConfigWebServer::handleRoot()
{
    startTime = millis();


    if (isWifiSetupRunning())
    {
        server.send(
            200,
            "text/html; charset=utf-8",
            connectingPage()
        );

        return;
    }


    server.send(
        200,
        "text/html; charset=utf-8",
        htmlPage(false)
    );
}


// ============================================================================
// SAVE HANDLER
// ============================================================================

void ConfigWebServer::handleSave()
{
    startTime = millis();


    // =========================================================================
    // SLEEP
    // =========================================================================

    if (
        server.hasArg("sleep")
    )
    {
        String value =
            server.arg("sleep");


        int separator =
            value.indexOf(':');


        if (
            separator > 0
        )
        {
            config.sleepHour =
                value.substring(
                    0,
                    separator
                ).toInt();


            config.sleepMinute =
                value.substring(
                    separator + 1
                ).toInt();
        }
    }


    // =========================================================================
    // WAKE
    // =========================================================================

    if (
        server.hasArg("wake")
    )
    {
        String value =
            server.arg("wake");


        int separator =
            value.indexOf(':');


        if (
            separator > 0
        )
        {
            config.wakeupHour =
                value.substring(
                    0,
                    separator
                ).toInt();


            config.wakeupMinute =
                value.substring(
                    separator + 1
                ).toInt();
        }
    }


    // =========================================================================
    // HEADER
    // =========================================================================

    config.header1 =
        server.hasArg("header1");


    config.header2 =
        server.hasArg("header2");


    // =========================================================================
    // WERTE BEGRENZEN
    // =========================================================================

    if (
        config.sleepHour > 23
    )
        config.sleepHour = 23;


    if (
        config.sleepMinute > 59
    )
        config.sleepMinute = 59;


    if (
        config.wakeupHour > 23
    )
        config.wakeupHour = 23;


    if (
        config.wakeupMinute > 59
    )
        config.wakeupMinute = 59;


    // =========================================================================
    // SPEICHERN
    // =========================================================================

    save();


    configChanged =
        true;


    Serial.println();
    Serial.println(
        "[CONFIG] Neue Einstellungen:"
    );


    Serial.printf(
        "  Sleep:   %02d:%02d\n",
        config.sleepHour,
        config.sleepMinute
    );


    Serial.printf(
        "  Wake:    %02d:%02d\n",
        config.wakeupHour,
        config.wakeupMinute
    );


    Serial.printf(
        "  Header1: %s\n",
        config.header1
            ? "ON"
            : "OFF"
    );


    Serial.printf(
        "  Header2: %s\n",
        config.header2
            ? "ON"
            : "OFF"
    );


    server.send(
        200,
        "text/html; charset=utf-8",
        htmlPage(true)
    );
}


// ============================================================================
// WLAN VERBINDEN
//
// Nimmt nur den Auftrag entgegen. Verbunden wird danach in handle(), weil der
// Verbindungsaufbau den Funkkanal des eigenen Access Points wechseln kann und
// eine erst danach gesendete Antwort das Handy oft nicht mehr erreicht.
// ============================================================================

void ConfigWebServer::handleWifi()
{
    startTime = millis();


    if (isWifiSetupRunning())
    {
        redirectToRoot();

        return;
    }


    String newSSID =
        server.arg("ssid");


    if (
        newSSID.length() == 0
    )
    {
        wifiSetupState =
            WifiSetupState::Failed;

        wifiSetupError =
            "Bitte zuerst ein WLAN auswählen.";

        redirectToRoot();

        return;
    }


    // =========================================================================
    // PASSWORT
    //
    // Leer = gespeichertes Passwort, aber nur für das gespeicherte WLAN.
    // Bei einem anderen WLAN bedeutet leer: offenes Netz ohne Passwort.
    // =========================================================================

    String newPassword =
        server.arg("password");


    if (
        newPassword.length() == 0 &&
        newSSID == config.wifiSSID
    )
    {
        newPassword =
            config.wifiPassword;
    }


    pendingSSID =
        newSSID;

    pendingPassword =
        newPassword;

    wifiSetupTime =
        millis();

    wifiSetupState =
        WifiSetupState::Requested;


    // Umleitung: Neuladen der Seite schickt das Formular nicht erneut ab
    redirectToRoot();
}


// ============================================================================
// WLAN EINRICHTUNG: ABLAUF
// ============================================================================

bool ConfigWebServer::isWifiSetupRunning() const
{
    return
        wifiSetupState == WifiSetupState::Requested ||
        wifiSetupState == WifiSetupState::Connecting;
}


void ConfigWebServer::processWifiSetup()
{
    unsigned long elapsed =
        millis() - wifiSetupTime;


    if (wifiSetupState == WifiSetupState::Requested)
    {
        if (elapsed >= WIFI_CONNECT_DELAY_MS)
        {
            beginWifiSetup();
        }

        return;
    }


    wl_status_t status =
        WiFi.status();


    if (
        status == WL_CONNECTED ||
        elapsed >= WIFI_CONNECT_TIMEOUT_MS
    )
    {
        finishWifiSetup(status);
    }
}


void ConfigWebServer::beginWifiSetup()
{
    Serial.println();
    Serial.print(
        "[CONFIG] Versuche WLAN-Verbindung: "
    );

    Serial.println(
        pendingSSID
    );


    restoreOldWifi =
        WiFi.status() == WL_CONNECTED;


    // Altes WLAN zuerst wirklich trennen. WiFi.begin() tut das nicht sofort,
    // WiFi.status() würde sonst noch "verbunden" für das alte WLAN melden.
    WiFi.disconnect(false, false);


    unsigned long disconnectStart =
        millis();


    while (
        WiFi.status() == WL_CONNECTED &&
        millis() - disconnectStart < 2000UL
    )
    {
        delay(20);
    }


    // Während des Versuchs darf das SDK selbst wiederholen
    WiFi.setAutoReconnect(true);


    WiFi.begin(
        pendingSSID.c_str(),
        pendingPassword.c_str()
    );


    wifiSetupTime =
        millis();

    wifiSetupState =
        WifiSetupState::Connecting;
}


void ConfigWebServer::finishWifiSetup(
    wl_status_t status
)
{
    WiFi.setAutoReconnect(false);


    // Ab jetzt wieder die volle Zeit bis zum automatischen Beenden
    startTime =
        millis();


    if (status == WL_CONNECTED)
    {
        Serial.print(
            "[CONFIG] WLAN erfolgreich verbunden, IP: "
        );

        Serial.println(
            WiFi.localIP()
        );


        // Neue Daten erst jetzt speichern
        setWifiCredentials(
            pendingSSID,
            pendingPassword
        );

        save();


        configChanged =
            true;

        wifiSetupState =
            WifiSetupState::Connected;
    }
    else
    {
        Serial.printf(
            "[CONFIG] WLAN-Verbindung fehlgeschlagen (Status %d)\n",
            (int)status
        );


        wifiSetupError =
            "Verbindung mit \"" + pendingSSID + "\" fehlgeschlagen: ";


        if (status == WL_WRONG_PASSWORD)
        {
            wifiSetupError +=
                "Das Passwort ist falsch.";
        }
        else if (status == WL_NO_SSID_AVAIL)
        {
            wifiSetupError +=
                "Das WLAN wurde nicht gefunden "
                "(nur 2,4 GHz wird unterstützt).";
        }
        else
        {
            wifiSetupError +=
                "Bitte Passwort und Empfang prüfen.";
        }


        wifiSetupState =
            WifiSetupState::Failed;


        // Versuch abbrechen, damit der eigene AP stabil bleibt
        WiFi.disconnect(false, false);


        // War vorher ein WLAN verbunden, dorthin zurück
        if (
            restoreOldWifi &&
            strlen(config.wifiSSID) > 0
        )
        {
            WiFi.begin(
                config.wifiSSID,
                config.wifiPassword
            );
        }
    }


    pendingPassword =
        "";
}


// ============================================================================
// WLAN EINRICHTUNG: SEITEN
// ============================================================================

void ConfigWebServer::handleWifiState()
{
    server.sendHeader(
        "Cache-Control",
        "no-store"
    );

    server.send(
        200,
        "text/plain",
        isWifiSetupRunning()
            ? "busy"
            : "done"
    );
}


void ConfigWebServer::redirectToRoot()
{
    server.sendHeader(
        "Location",
        "/"
    );

    server.send(
        303,
        "text/plain",
        ""
    );
}


String ConfigWebServer::connectingPage()
{
    String html = F(
        "<!DOCTYPE html>"
        "<html>"
        "<head>"
        "<meta charset='UTF-8'>"
        "<meta name='viewport' "
        "content='width=device-width,initial-scale=1'>"
        "<title>Woerteruhr</title>"

        // Abfrage im Hintergrund: übersteht auch, wenn das Handy den
        // Access Point kurz verliert.
        "<script>"
        "function poll(){"
            "var x=new XMLHttpRequest();"
            "x.open('GET','/wifistate');"
            "x.timeout=4000;"
            "x.onloadend=function(){"
                "if(x.status==200&&x.responseText=='done')"
                    "location.replace('/');"
                "else setTimeout(poll,2000);"
            "};"
            "x.send();"
        "}"
        "setTimeout(poll,2000);"
        "</script>"

        "</head>"
        "<body style='font-family:Arial,sans-serif;margin:20px'>"
        "<h1>Verbinde...</h1>"
        "<p>Die Uhr verbindet sich mit <b>"
    );


    html +=
        htmlEscape(pendingSSID);


    html += F(
        "</b>. Das dauert bis zu 30 Sekunden.</p>"
        "<p>Falls dein Handy dabei die Verbindung verliert: wieder mit dem "
        "WLAN <b>WordClock</b> verbinden und "
        "<a href='/'>diese Seite neu laden</a>.</p>"
        "</body>"
        "</html>"
    );


    return html;
}


String ConfigWebServer::wifiSetupMessage()
{
    if (wifiSetupState == WifiSetupState::Connected)
    {
        return
            "<div class='message connected'>"
            "✓ Mit \"" + htmlEscape(pendingSSID) +
            "\" verbunden und gespeichert"
            "</div>";
    }


    if (wifiSetupState == WifiSetupState::Failed)
    {
        return
            "<div class='message notconnected'>"
            "✗ " + htmlEscape(wifiSetupError) +
            "</div>";
    }


    return "";
}


String ConfigWebServer::htmlEscape(
    String text
)
{
    text.replace("&", "&amp;");
    text.replace("\"", "&quot;");
    text.replace("'", "&#39;");
    text.replace("<", "&lt;");
    text.replace(">", "&gt;");

    return text;
}


// ============================================================================
// WLAN SCAN
//
// Wird automatisch beim Start ausgeführt.
// ============================================================================

void ConfigWebServer::scanWifi()
{
    Serial.println();
    Serial.println(
        "[CONFIG] WLAN-Scan gestartet"
    );


    // -------------------------------------------------------------------------
    // AP + Station
    // -------------------------------------------------------------------------

    WiFi.mode(
        WIFI_AP_STA
    );


    // -------------------------------------------------------------------------
    // Alte Ergebnisse löschen
    // -------------------------------------------------------------------------

    WiFi.scanDelete();


    wifiNetworkCount =
        0;


    // -------------------------------------------------------------------------
    // Scan
    // -------------------------------------------------------------------------

    int count =
        WiFi.scanNetworks(
            false,
            true
        );


    Serial.printf(
        "[CONFIG] %d WLAN(s) gefunden\n",
        count
    );


    if (
        count <= 0
    )
    {
        Serial.println(
            "[CONFIG] Keine WLANs gefunden"
        );

        return;
    }


    // =========================================================================
    // Ergebnisse übernehmen
    // =========================================================================

    for (
        int i = 0;
        i < count &&
        wifiNetworkCount < MAX_WIFI_NETWORKS;
        i++
    )
    {
        String ssid =
            WiFi.SSID(i);


        // ---------------------------------------------------------------------
        // Leere SSIDs ignorieren
        // ---------------------------------------------------------------------

        if (
            ssid.length() == 0
        )
        {
            continue;
        }


        wifiNetworks[
            wifiNetworkCount
        ].ssid =
            ssid;


        wifiNetworks[
            wifiNetworkCount
        ].rssi =
            WiFi.RSSI(i);


        wifiNetworks[
            wifiNetworkCount
        ].secure =
            (
                WiFi.encryptionType(i)
                != ENC_TYPE_NONE
            );


        wifiNetworkCount++;
    }


    // -------------------------------------------------------------------------
    // Scan-Ergebnisse löschen
    //
    // Unsere kopierten Ergebnisse bleiben erhalten.
    // -------------------------------------------------------------------------

    WiFi.scanDelete();


    Serial.printf(
        "[CONFIG] %d WLAN(s) fuer Webseite gespeichert\n",
        wifiNetworkCount
    );
}


// ============================================================================
// CLOSE
// ============================================================================

void ConfigWebServer::handleClose()
{
    if (isWifiSetupRunning())
    {
        redirectToRoot();

        return;
    }


    server.send(
        200,
        "text/html; charset=utf-8",

        "<!DOCTYPE html>"

        "<html>"

        "<head>"

        "<meta charset='UTF-8'>"

        "<meta name='viewport' "
        "content='width=device-width,initial-scale=1'>"

        "<title>Woerteruhr</title>"

        "</head>"

        "<body>"

        "<h1>Auswahl beendet</h1>"

        "<p>Der Webserver wurde geschlossen.</p>"

        "</body>"

        "</html>"
    );


    delay(100);


    stop();
}


// ============================================================================
// WLAN CREDENTIALS
// ============================================================================

void ConfigWebServer::setWifiCredentials(
    const String& ssid,
    const String& password
)
{
    memset(
        config.wifiSSID,
        0,
        sizeof(config.wifiSSID)
    );


    memset(
        config.wifiPassword,
        0,
        sizeof(config.wifiPassword)
    );


    ssid.toCharArray(
        config.wifiSSID,
        sizeof(config.wifiSSID)
    );


    password.toCharArray(
        config.wifiPassword,
        sizeof(config.wifiPassword)
    );
}


// ============================================================================
// GET WLAN SSID
// ============================================================================

String ConfigWebServer::getWifiSSID() const
{
    return String(
        config.wifiSSID
    );
}


// ============================================================================
// GET WLAN PASSWORT
// ============================================================================

String ConfigWebServer::getWifiPassword() const
{
    return String(
        config.wifiPassword
    );
}


// ============================================================================
// WIFI STATUS CLASS
// ============================================================================

String ConfigWebServer::wifiStatusClass()
{
    if (
        WiFi.status() ==
        WL_CONNECTED
    )
    {
        return
            "connected";
    }


    return
        "notconnected";
}


// ============================================================================
// WIFI NETWORK OPTIONS
// ============================================================================

String ConfigWebServer::wifiNetworkOptions()
{
    String html;


    // =========================================================================
    // Bereits gespeichertes WLAN
    // =========================================================================

    String currentSSID =
        String(
            config.wifiSSID
        );


    // =========================================================================
    // Keine Netzwerke
    // =========================================================================

    if (
        wifiNetworkCount == 0
    )
    {
        html +=
            "<option value=''>"
            "Keine WLANs gefunden"
            "</option>";


        return html;
    }


    // =========================================================================
    // Gespeichertes WLAN nicht in Reichweite -> bewusste Auswahl verlangen
    // =========================================================================

    bool currentFound =
        false;


    for (
        int i = 0;
        i < wifiNetworkCount;
        i++
    )
    {
        if (
            wifiNetworks[i].ssid == currentSSID
        )
        {
            currentFound =
                true;
        }
    }


    if (
        !currentFound
    )
    {
        html +=
            "<option value='' selected disabled>"
            "Bitte WLAN wählen"
            "</option>";
    }


    // =========================================================================
    // Netzwerke
    // =========================================================================

    for (
        int i = 0;
        i < wifiNetworkCount;
        i++
    )
    {
        String ssid =
            wifiNetworks[i].ssid;


        html +=
            "<option value='";


        // ---------------------------------------------------------------------
        // HTML absichern
        // ---------------------------------------------------------------------

        String escapedSSID =
            htmlEscape(ssid);


        html +=
            escapedSSID;


        html +=
            "'";


        // ---------------------------------------------------------------------
        // Aktuelles WLAN automatisch auswählen
        // ---------------------------------------------------------------------

        if (
            ssid == currentSSID
        )
        {
            html +=
                " selected";
        }


        html +=
            ">";


        html +=
            escapedSSID;


        html +=
            " (";


        html +=
            String(
                wifiNetworks[i].rssi
            );


        html +=
            " dBm)";


        if (
            wifiNetworks[i].secure
        )
        {
            html +=
                " 🔒";
        }
        else
        {
            html +=
                " 🔓";
        }


        html +=
            "</option>";
    }


    return html;
}


// ============================================================================
// HTML
// ============================================================================

String ConfigWebServer::htmlPage(
    bool saved
)
{
    String html;


    // =========================================================================
    // HEADER
    // =========================================================================

    html += F(
        "<!DOCTYPE html>"

        "<html>"

        "<head>"

        "<meta charset='UTF-8'>"

        "<meta name='viewport' "
        "content='width=device-width,initial-scale=1'>"

        "<title>Woerteruhr</title>"


        "<style>"

        "body{"
            "font-family:Arial,sans-serif;"
            "margin:20px;"
            "max-width:600px;"
            "color:#222;"
        "}"


        "h1{"
            "font-size:28px;"
            "margin-bottom:20px;"
        "}"


        "h2{"
            "font-size:22px;"
            "margin-top:30px;"
        "}"


        ".status{"
            "background:#f3f3f3;"
            "border:1px solid #ccc;"
            "border-radius:8px;"
            "padding:16px;"
            "margin-bottom:25px;"
        "}"


        ".statusTitle{"
            "font-size:20px;"
            "font-weight:bold;"
            "margin-bottom:12px;"
        "}"


        ".connected{"
            "color:#008000;"
            "font-weight:bold;"
        "}"


        ".notconnected{"
            "color:#c00000;"
            "font-weight:bold;"
        "}"


        ".info{"
            "margin-top:8px;"
        "}"


        ".wifiBox{"
            "border:1px solid #ccc;"
            "border-radius:8px;"
            "padding:16px;"
        "}"


        "label{"
            "display:block;"
            "margin-top:16px;"
            "font-size:18px;"
        "}"


        "select,"
        "input[type=text],"
        "input[type=password],"
        "input[type=time]{"
            "font-size:18px;"
            "padding:10px;"
            "margin-top:6px;"
            "width:100%;"
            "box-sizing:border-box;"
        "}"


        "input[readonly]{"
            "background:#f2f2f2;"
        "}"


        "button{"
            "padding:12px 20px;"
            "font-size:17px;"
            "border:0;"
            "border-radius:6px;"
            "cursor:pointer;"
            "margin-top:15px;"
        "}"


        ".hint{"
            "font-size:14px;"
            "color:#666;"
            "margin-top:6px;"
            "line-height:1.4;"
        "}"


        ".message{"
            "margin-top:20px;"
            "padding:14px;"
            "border:1px solid #999;"
            "border-radius:8px;"
            "background:#f5f5f5;"
        "}"


        ".check{"
            "margin-top:20px;"
        "}"


        ".check label{"
            "margin-top:12px;"
        "}"


        "input[type=checkbox]{"
            "width:20px;"
            "height:20px;"
            "vertical-align:middle;"
            "margin-right:8px;"
        "}"


        "</style>"


        "</head>"


        "<body>"


        "<h1>Woerteruhr</h1>"
    );


    // =========================================================================
    // STATUS GANZ OBEN
    // =========================================================================

    html += F(
        "<div class='status'>"

        "<div class='statusTitle'>"
        "Status"
        "</div>"


        "<div>"
        "<b>Haus-WLAN:</b> "
    );


    html +=
        "<span class='";


    html +=
        wifiStatusClass();


    html +=
        "'>";


    if (
        WiFi.status() ==
        WL_CONNECTED
    )
    {
        html +=
            "✓ Verbunden";
    }
    else
    {
        html +=
            "✗ Nicht verbunden";
    }


    html +=
        "</span>";


    html +=
        "</div>";


    // =========================================================================
    // SSID
    // =========================================================================

    // Ohne Verbindung klar als "gespeichert" anzeigen, damit das alte WLAN
    // nicht wie das aktuelle aussieht.

    if (
        WiFi.status() ==
        WL_CONNECTED
    )
    {
        html +=
            "<div class='info'>"
            "<b>SSID:</b> ";

        html +=
            htmlEscape(WiFi.SSID());
    }
    else
    {
        html +=
            "<div class='info'>"
            "<b>Gespeichertes WLAN:</b> ";

        if (
            strlen(config.wifiSSID) > 0
        )
        {
            html +=
                htmlEscape(config.wifiSSID);

            html +=
                " (nicht verbunden)";
        }
        else
        {
            html +=
                "keines";
        }
    }


    html +=
        "</div>";


    // =========================================================================
    // IP
    // =========================================================================

    html +=
        "<div class='info'>"
        "<b>IP-Adresse:</b> ";


    if (
        WiFi.status() ==
        WL_CONNECTED
    )
    {
        html +=
            WiFi.localIP().toString();
    }
    else
    {
        html +=
            "-";
    }


    html +=
        "</div>";


    // =========================================================================
    // EIGENER AP
    // =========================================================================

    html +=
        "<div class='info'>"
        "<b>Konfigurations-IP:</b> ";


    html +=
        WiFi.softAPIP().toString();


    html +=
        "</div>";


    html +=
        "</div>";


    // =========================================================================
    // WLAN
    // =========================================================================

    html +=
        wifiSetupMessage();


    html += F(
        "<h2>WLAN</h2>"


        "<div class='wifiBox'>"


        "<form action='/wifi' method='POST'>"


        "<label for='ssid'>"
        "Gefundene WLANs"
        "</label>"


        "<select "
        "id='ssid' "
        "name='ssid' "
        "required>"
    );


    html +=
        wifiNetworkOptions();


    html += F(
        "</select>"


        "<label>"
        "Passwort"
        "</label>"


        "<input "
        "type='password' "
        "name='password' "
        "autocomplete='new-password' "
        "maxlength='63'>"


        "<div class='hint'>"

        "Für ein neues WLAN immer das Passwort eingeben. "
        "Nur beim bereits gespeicherten WLAN kann das Feld "
        "leer bleiben."

        "</div>"


        "<button type='submit'>"

        "Mit WLAN verbinden"

        "</button>"


        "</form>"


        "<form action='/scan' method='GET'>"

        "<button type='submit'>"

        "WLANs erneut scannen"

        "</button>"

        "</form>"


        "</div>"
    );


    // =========================================================================
    // SPEICHERBESTÄTIGUNG
    // =========================================================================

    if (
        saved
    )
    {
        html += F(
            "<div class='message'>"

            "<b>Einstellungen gespeichert ✓</b>"

            "</div>"
        );
    }


    // =========================================================================
    // UHR
    // =========================================================================

    html += F(
        "<h2>Uhr</h2>"


        "<form action='/save' method='GET'>"


        "<label>"
        "Einschlafen"
        "</label>"
    );


    // =========================================================================
    // SLEEP TIME
    // =========================================================================

    html +=
        "<input "
        "type='time' "
        "name='sleep' "
        "value='";


    if (
        config.sleepHour < 10
    )
        html +=
            "0";


    html +=
        String(
            config.sleepHour
        );


    html +=
        ":";


    if (
        config.sleepMinute < 10
    )
        html +=
            "0";


    html +=
        String(
            config.sleepMinute
        );


    html +=
        "'>";


    // =========================================================================
    // WAKE TIME
    // =========================================================================

    html += F(
        "<label>"
        "Aufwachen"
        "</label>"
    );


    html +=
        "<input "
        "type='time' "
        "name='wake' "
        "value='";


    if (
        config.wakeupHour < 10
    )
        html +=
            "0";


    html +=
        String(
            config.wakeupHour
        );


    html +=
        ":";


    if (
        config.wakeupMinute < 10
    )
        html +=
            "0";


    html +=
        String(
            config.wakeupMinute
        );


    html +=
        "'>";


    // =========================================================================
    // HEADER
    // =========================================================================

    html += F(
        "<div class='check'>"


        "<label>"

        "<input "
        "type='checkbox' "
        "name='header1' "
    );


    if (
        config.header1
    )
    {
        html +=
            "checked";
    }


    html += F(
        "> Header 1 anzeigen"

        "</label>"


        "<label>"

        "<input "
        "type='checkbox' "
        "name='header2' "
    );


    if (
        config.header2
    )
    {
        html +=
            "checked";
    }


    html += F(
        "> Header 2 anzeigen"

        "</label>"


        "</div>"


        "<button type='submit'>"

        "Einstellungen speichern"

        "</button>"


        "</form>"


        // =========================================================================
        // CLOSE
        // =========================================================================

        "<form action='/close' method='GET'>"

        "<button type='submit'>"

        "Auswahl beenden"

        "</button>"

        "</form>"


        "</body>"

        "</html>"
    );


    return html;
}


// ============================================================================
// GET SLEEP
// ============================================================================

uint8_t ConfigWebServer::getSleepHour() const
{
    return config.sleepHour;
}


uint8_t ConfigWebServer::getSleepMinute() const
{
    return config.sleepMinute;
}


// ============================================================================
// GET WAKEUP
// ============================================================================

uint8_t ConfigWebServer::getWakeupHour() const
{
    return config.wakeupHour;
}


uint8_t ConfigWebServer::getWakeupMinute() const
{
    return config.wakeupMinute;
}


// ============================================================================
// GET HEADER
// ============================================================================

bool ConfigWebServer::getHeader1() const
{
    return config.header1;
}


bool ConfigWebServer::getHeader2() const
{
    return config.header2;
}