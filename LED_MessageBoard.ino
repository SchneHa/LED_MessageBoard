/*
***************************************************************************
  A 1024 (16x8x8) LED matrix WiFi message board with rotary encoder,
  BME280 sensor and a web interface with new message notification
  by ericBcreator

  It connects to Wifi and a timeserver and then displays date, time,
  sunrise and sunset for a set location, sensors reading of the 
  temperature, humidity and air pressure, current weather and forecasts 
  from openweather.map for multiple cities, top headlines from 
  NewsApi.org, stock data from Twelve Data and random Wikipedia items.
  
  A rotary encoder selects between the default display 'carousel',
  one news category, stock or weather data, no messages or it resets 
  the ESP.

  There is web access (enter the IP address of the ESP32 which is 
  displayed at startup in a browser) for displaying custom texts and 
  access to some controls. A buzzer plays a notification sound whenever 
  a new message is received.
***************************************************************************
  components:
  - ESP32 Dev Module
  - 16 x 8x8 MAX7219 LED matrices
  - BME280 sensor
  - rotary encoder
  - buzzer
  - light sensor
***************************************************************************
  last updated 20190411 by ericBcreator
  last updated 20261201 by Hans Schneider
   
  20181231: solved Raeren Openweather error
  20190126: added Youtube api support
  20190202: added IP to menu and menuItem numbers
  20190328: fixed webinterface for menuItem numbers
  20190406: added na_maxCallsPerDay for newsapi
            added clickable urls for newsapi and wikipedia for the webserver
  20190410: added light sensor support for setting the brightness of the leds
  20261201: Libraries / ESP32 core
            - migrated from ArduinoJson 5 to ArduinoJson 7 (JsonDocument, deserializeJson with filter, direct stream parsing)
            - added #include <WiFi.h> (needed with ESP32 core 3.x)
            - buzzer: ledc functions of ESP32 core 3.x (ledcAttach, ledcChangeFrequency, ledcDetach)
            - removed the YoutubeApi library (only works with ArduinoJson 5), the YouTube statistics are
              now read directly from the YouTube Data API v3
            - copies of core libraries (WiFiClientSecure, ...) in the Arduino libraries folder must be removed

            Network / APIs
            - all requests via HTTPS (WiFiClientSecure) with HTTP/1.0 (no chunked encoding) and a User-Agent
            - fetchJson(): reads the complete answer first, one second attempt on incomplete or invalid
              JSON (IncompleteInput), no retry on HTTP errors like 401 or 429
            - NewsAPI: free plan allows 100 requests per day (na_maxCallsPerDay), country code in lower case,
              top-headlines delivers no articles for Germany, therefore /v2/everything with the domains in
              na_domains is used (na_useEverything = true), menu categories become search words
              (menuNewsQuery), new try after 60 seconds if a request fails, one immediate second attempt
              on an empty article list
            - NewsAPI buffering: one request loads na_bufferSize articles (10), they are shown one after another,
              the next request is made when all are shown (and the pause for the daily limit has passed),
              until then the buffered articles are shown again; "[Removed]" articles are skipped
            - stock data: Alpha Vantage rejects requests from the ESP32 (IPv4) with its request limit,
              replaced by Twelve Data (td_APIKEY, td_symbolIDs, td_symbolName, td_maxCallsPerDay),
              Bitcoin as BTC/EUR, last message per symbol is repeated during the pause between two requests,
              "Nasdaq Frankfurt" removed (needs a paid plan), "DAX" is the Global X DAX Germany ETF (USD)
            - Wikipedia: request corrected (duplicate generator removed), page id read with a wildcard filter
            - API keys, SSID and password replaced by placeholders: enter your own

            Display / texts
            - connection message is now "verbunden (-69 dBm) mit 192.168.1.153" (msgWifiTo)
            - utf8AsciiStr(): counter was uint8_t and overflowed at 256 characters, the beginning of long
              texts (Wikipedia) was overwritten and missing on the display and on the web page
            - parseGet(): same overflow (uint8_t i and count) for texts longer than 255 characters
            - wind direction: 16 sectors of 22.5 degrees, sector 0 centered on north (was shifted)
            - dayAsString(), monthAsString(), monthAsStringShort(): range check 1..7 and 1..12
            - checkDST(): missing parentheses added
            - lastReResult initialised, division by zero with totalResults = 0 prevented
            - text corrections for weather and news only on the text fields, not on the whole JSON

            Serial monitor (DEBUG)
            - debugPrintln() shows the special degree characters as plain text (deg C / deg F)
            - shows the requests (GET ...), the filtered JSON of NewsAPI, the answer of Twelve Data,
              the HTTP status and JSON errors, pause messages ("Pause zwischen zwei Abrufen")

            OTA
            - over-the-air update via ArduinoOTA (hostname ota_hostname, optional ota_password),
              progress is shown on the display ("OTA 45%")

            Web interface
            - an empty connection (browsers open them in advance) no longer blocks the sketch: 2 second
              timeout, clock and scrolling text keep running while waiting
            - the web page is built in memory (PageBuffer) and sent in one piece, no more stuttering
            - after every action (buttons, custom text) the browser is redirected to "/" (HTTP 303),
              so a browser refresh does not repeat the action (restart, custom text with buzzer)
            - ESP32 Reset: restart 3 seconds after the click (restartAt), the page shows a notice

***************************************************************************
  Arduino IDE
  Board: "ESP32 DEV Module"
  Port: "dev/cu.usbserial-0001" or "LED-Matrix at 192.168.1.153"
  CPU Frequency: "240MHz (WiFi/BT)"
  Core Debug Level: "None"
  Erase All Flash Before Sketch Upload: "Disable"
  Events Run On: "Core 1"
  Flash Frequency: "80MHz"
  Flash Mode: "QIO"
  Flash Size: "4MB (32Mb)"
  JTAG Adapter: "Disabled"
  Arduino Runs On: "Core 1"
  Partition Scheme: "Minimal SpiFFS (1.9MB APP with OTA/128kb SPIFFS)"
  PSRAM: "Disabled"
  Upload Speed: "921600"
  Zigbee Mode: "Disabled"
***************************************************************************
  This code is free for personal use, not for commercial purposes.
  Please leave this header intact.

  contact: ericBcreator@gmail.com
***************************************************************************
*/

#define FN_ARRAY_SIZE(x) (sizeof(x)/sizeof(x[0]))  // Generic macro for obtaining number of elements of an array

#define DEBUG                                   // enable debugging messages
//#define DEBUG_FAST                            // skip wifi/timeserver connect messages
//#define DEBUG_NEWSAPI_NC                      // do not connect to Newsapi.org (to save the number of daily requests)

#define LOCAL_LANG                              // @EB-setup use local language (user-definable, otherwise use English)
#define CONVERT_UTF8                            // @EB-setup converts UTF8 'special' characters to the Parola font set
#define WEBSERVER                               // @EB-setup enable webserver and web access
#define BUZZER                                  // @EB-setup use buzzer for new messages from the webserver

//
// Include libraries
//

#include <Adafruit_BME280.h>                    // BME280 library
#include <ArduinoJson.h>                        // ArduinoJson library V7.x (tested with 7.4.x)
#include <Dusk2Dawn.h>                          // Dusk2Dawn sunrise sunset library
#include <MD_MAX72xx.h>                         // Needed for Parola
#include <MD_Parola.h>                          // Parola LED library
#include <RotaryEncoder.h>                      // Rotary encoder library
#include <SPI.h>                                // Needed for the radiohead library
#include <TimeLib.h>                            // Time library
#include <WiFi.h>                               // WiFi library (must be included explicitly with ESP32 core 3.x)
#include <WiFiClientSecure.h>                   // WiFi library
#include <ESPmDNS.h>                            // mDNS (needed for OTA)
#include <ArduinoOTA.h>                          // OTA update (part of the ESP32 core)
#include <WiFiUdp.h>                            // Udp library

#include "Font_Data_Numeric.h"                  // local file: font data for time

#ifdef CONVERT_UTF8
  #include "Font_Data_UTF8.h"                   // local file: font data for UTF8 support
#endif


//
// LED matrix setup and pins definition
//

#define HARDWARE_TYPE MD_MAX72XX::FC16_HW       // @EB-setup define the type of hardware connected
#define CLK_PIN     18                          // @EB-setup CLK / SCK pin number  (EB setup: yellow)
#define DATA_PIN    23                          // @EB-setup DIN / MOSI pin number (EB setup: brown)
#define CS_PIN      5                           // @EB-setup LOAD / SS pin number  (EB setup: green)
#define MAX_DEVICES 16                          // @EB-setup num of LED matrices
#define MAX_ZONES   3                           // num of zones
MD_Parola PD = MD_Parola(HARDWARE_TYPE, CS_PIN, MAX_DEVICES);

//
// BME280 setup
//

Adafruit_BME280 bme;                            // connect via I2C pin 21 SDA and 22 SCL
uint8_t bme_address = 0x76;                     // @EB-setup set to 0x76 or 0x77
float bmeOffset = -2.6;                         // @EB-setup calibration value for temperature (-3.6, -3,9)

//
// Rotary encoder setup
//

#define RE_PINA 14                              // @EB-setup pinA / clock pin number
#define RE_PINB 12                              // @EB-setup pinB / data pin number
#define RE_SWITCH 4                             // @EB-setup switch / switch pin number

RotaryEncoder RE_encoder(RE_PINA, RE_PINB);     // initialize the rotary encoder
int reLastPos = 0;
int reLastSwitchState = 0;

//
// Buzzer setup
//

#define BUZZER_PIN 15                           // @EB-setup buzzer pin
int buzz_volume = 50;                           // @EB-share buzzer volume (duty cycle 0-100)
int buzz_channel = 0;
int buzz_resolution = 8;

//
// Light sensor setup
//

#define LS_ACTIVE                               // @EB-setup comment this line when not using a light sensor (set the brightness with pd_brightness instead)
#define LS_PIN 35                               // @EB-setup light sensor pin

int ls_minValue = 0;                            // @EB-setup min brightness (0-15)
int ls_maxValue = 15;                           // @EB-setup max brightness (0-15)
int ls_delay = 250;                             // @EB-setup delay time for checking the light sensor (in milliseconds)
int ls_triggerStep = 1;                         // @EB-setup if value 1 causes flickering try 2 or 3
int ls_corr = 300;                              // @EB-setup correction of light sensor, set value higher if brightness is too high

long ls_lastTime = 0;

//
// Initialize variables
//

/* WiFi connection */
const char * ssid     = "YOUR SSID";            // @EB-setup WiFi SSID
const char * password = "YOUR PASSWORD";        // @EB-setup WiFi password

int wifiTimeout = 30000;                        // WiFi timeout (in milliseconds)

/* http(s) requests */
const unsigned long httpTimeout = 5000;         // max. wait time for the first byte of an answer (in milliseconds)

/* location for sunrise and sunset */
char d2d_City[] = "Eynatten";                   // @EB-share City name
float d2d_longitude = 50.6982611;               // @EB-share (note: values are swapped on purpose, Dusk2Dawn expects latitude first)
float d2d_latitude = 6.09620556;                // @EB-share
int d2d_timezone = 1;                           // @EB-share UTC timezone offset

/* openweathermap connection */
const char * ow_servername = "api.openweathermap.org";              // remote server openweathermap.org
const int ow_port = 443;                                            // port for secure connection
const String ow_APIKEY = "YOUR_OPENWEATHERMAP_KEY";                 // @EB-setup personal api key for retrieving the weather data. leave empty to skip

#ifdef LOCAL_LANG
  const String ow_language = "DE";                                  // @EB-setup openweather language
#else
  const String ow_language = "EN";
#endif

int ow_cityIDLoop = 0;

// get the ID at https://openweathermap.org/ type the city, click search and click on the town
// then check the link, like this: https://openweathermap.org/city/5128581 5128581 is the ID for New York
// @EB-share 

String ow_cityIDs[] = {
  "3247449",  // @EB-share Aachen
  "2788411",  // @EB-share Raeren
  "2950159",  // @EB-share Berlin
  "2886242"   // @EB-share Köln (Umlaut angepasst s. unten bei der Abfrage-Routine OpenWeatherMap)
};

/* newsapi connection */
const char * na_servername = "newsapi.org";                         // remote server newsapi.org
const int na_port = 443;                                            // port for secure connection
const int na_maxCallsPerDay = 100;                                  // @EB-setup limit the calls per day. set to zero to disable
                                                                    // 100 max calls per day for the free developer plan

const String na_APIKEY = "YOUR_NEWSAPI_KEY";                        // @EB-setup personal api key. leave empty to skip

#ifdef LOCAL_LANG
  const String na_country = "de";                                   // @EB-setup country code for news (lower case, as in the NewsAPI documentation)
#else
  const String na_country = "us";
#endif

const int na_bufferSize = 10;                                       // @EB-setup number of articles loaded with one request (1-100)

// buffer for the loaded articles (one request fills the whole buffer, the articles are then shown one after another)
String na_bufSource[na_bufferSize];
String na_bufTitle[na_bufferSize];
String na_bufUrl[na_bufferSize];
int na_bufCount = 0;                                                // number of articles in the buffer
int na_bufIndex = 0;                                                // next article to show
int na_bufCat = -1;                                                 // news category the buffer was loaded for

// Fallback: if top-headlines returns no articles (totalResults 0), the sketch switches to the /v2/everything endpoint
// with a list of domains. The menu categories are then used as search words.
bool na_useEverything = true;                         // true: use /v2/everything from the start (top-headlines returns no articles for Germany). false: try top-headlines first

#ifdef LOCAL_LANG
  const String na_language = "de";
  const String na_domains = "tagesschau.de,spiegel.de,zeit.de,faz.net,sueddeutsche.de,welt.de,handelsblatt.com,focus.de,stern.de,heise.de";
  const String menuNewsQuery[] { "", "Wirtschaft", "Technologie", "", "Unterhaltung", "Gesundheit", "Wissenschaft", "Sport" } ;
#else
  const String na_language = "en";
  const String na_domains = "bbc.co.uk,cnn.com,theverge.com,techcrunch.com,nytimes.com";
  const String menuNewsQuery[] { "", "business", "technology", "", "entertainment", "health", "science", "sports" } ;
#endif

/* twelve data stock connection (api.twelvedata.com) */
const char * td_servername = "api.twelvedata.com";                  // remote server twelvedata
const int td_port = 443;                                            // port for secure connection
const int td_maxCallsPerDay = 500;                                  // @EB-setup limit the calls per day (free key: 800 credits per day, 8 per minute). set to zero to disable

const String td_APIKEY = "YOUR_TWELVEDATA_KEY";                     // @EB-setup personal api key. leave empty to skip

// @EB-share
// symbol, optionally followed by @MIC code of the exchange (e.g. "SYMBOL@XFRA", most non-US exchanges need a paid plan); BTC/EUR = Bitcoin in Euro
String td_symbolIDs[] = { "DAX", "DOW", "NDAQ", "SPGI", "AAPL", "GOOGL", "BTC/EUR" } ;      // "DAX" = Global X DAX Germany ETF (USD, NASDAQ)
String td_symbolName[] = { "DAX", "Dow Jones inc", "Nasdaq Inc", "S&P", "Apple", "Google", "Bitcoin EUR" };
String td_cache[FN_ARRAY_SIZE(td_symbolIDs)];                       // last message per symbol (shown while the limit pauses new requests)

int td_symbolIDLoop = 0;

/* wikipedia connection */
const int wp_port = 443;                                            // port for secure connection

#ifdef LOCAL_LANG
  const char * wp_servername = "de.wikipedia.org";                  // @EB-setup country code for wikipedia
#else
  const char * wp_servername = "en.wikipedia.org";
#endif

/* youtube connection */
const String yt_APIKEY = "";                                        // @EB-setup personal api key. leave empty to skip
const String yt_CHANNELID = "################################";     // @EB-setup personal channel ID

/* message definitions */
#ifdef LOCAL_LANG // @EB-share
  char msgWifiConnecting[] =                    "...WiFi verbinden...";
  char msgWifiConnected[] =                     "verbunden";
  char msgWifiTo[] =                            "mit";
  char msgWifiFailed[] =                        "* WiFi Verbindung misslungen *";
  char msgConnectToTimeserver[] =               "...verbinden mit dem Zeitserver...";
  char msgTimeserverFailed[] =                  "* Verbindung mit Zeitserver misslungen *";
  char msgDSTon[] =                             "verbunden,  Sommerzeit ";
  char msgDSToff[] =                            "verbunden,  Winterzeit ";
  char msgResetting[] =                         "...auto reset...";  
  char msgOpenweatherFailed[] =                 "* Verbindung mit Openweathermap.org misslungen *";
  char msgNewsapiFailed[] =                     "* verbindung mit Newsapi.org misslungen *";
  char msgNewsapiError[] =                      "* Fehler beim Abholen von News von Newsapi.org *";
  char msgStockFailed[] =                       "* Verbindung mit Twelvedata.com misslungen *";
  char msgStockLimit[] =                        "* Twelvedata.com meldet: Anfragelimit erreicht *";
  char msgWikipediaFailed[] =                   "* Verbindung mit Wikipedia misslungen *"; 
  
  char msgNews[] =                              "Letzte News von";
  char msgSunrise[] =                           "Sonnenaufgang";
  char msgSunset[] =                            "Sonnenuntergang";
  char msgCurrentWeather[] =                    "Das Wetter in";
  char msgForecast[] =                          "Wettervorhersage für";
  char msgTemp[] =                              "Temperatur";
  char msgHumidity[] =                          "Luftfeuchtigkeit";
  char msgClouds[] =                            "Bewölkung";
  char msgRain[] =                              "Niederschlag";
  char msgWind[] =                              "Wind";
  char msgAVPrevious[] =                        "voriger Schlusskurs";
  char msgAVCurrent[] =                         "letzter Kurs";
  
  char msgSelected[] =                          "OK";
#else
  char msgWifiConnecting[] =                    "...wifi connecting...";
  char msgWifiConnected[] =                     "connected";
  char msgWifiTo[] =                            "to";
  char msgWifiFailed[] =                        "*failed connecting to wifi*";
  char msgConnectToTimeserver[] =               "...connecting to the timeserver...";
  char msgTimeserverFailed[] =                  "* failed connecting to the timeserver *";
  char msgDSTon[] =                             "connected, DST active";
  char msgDSToff[] =                            "connected, no DST";
  char msgResetting[] =                         "...auto reset...";
  char msgOpenweatherFailed[] =                 "* failed connecting to Openweathermap *";
  char msgNewsapiFailed[] =                     "* failed connecting to Newsapi.org *";
  char msgNewsapiError[] =                      "* failed retrieving news from Newsapi.org ";
  char msgStockFailed[] =                       "* failed connecting to Twelvedata.com *";
  char msgStockLimit[] =                        "* Twelvedata.com reports: request limit reached *";
  char msgWikipediaFailed[] =                   "* failed connecting to Wikipedia *"; 
  
  char msgNews[] =                              "Latest news from";
  char msgSunrise[] =                           "Sunrise";
  char msgSunset[] =                            "Sunset";
  char msgCurrentWeather[] =                    "Current weather in";
  char msgForecast[] =                          "Weather forecast for";
  char msgTemp[] =                              "temperature";
  char msgHumidity[] =                          "humidity";
  char msgClouds[] =                            "clouds";
  char msgRain[] =                              "rain";
  char msgWind[] =                              "wind";
  char msgAVPrevious[] =                        "previous close";
  char msgAVCurrent[] =                         "latest";
  
  char msgSelected[] =                          "OK";
#endif

/* menu setup */
// @EB-share
#ifdef LOCAL_LANG
  const String menu[] { 
    "Standard Zyklus",                          //  0
    "Schlagzeilen",                             //  1
    "Wirtschaft",                               //  2
    "Technologie",                              //  3
    "Allgemein",                                //  4
    "Unterhaltung",                             //  5
    "Gesundheit",                               //  6
    "Wissenschaft",                             //  7
    "Sport",                                    //  8
    "zufällige Wikipedia Artikel",              //  9
    "Börseninfo von Twelve Data",               // 10
    "Wetterbericht",                            // 11
    "Youtube",                                  // 12
    "Eigener Bericht",                          // 13
    "IP Adresse",                               // 14
    "Kein Bericht",                             // 15
    "- Reset"                                   // 16
  } ;
#else
  const String menu[] { 
    "Default carousel",                         //  0
    "Top headlines",                            //  1
    "Business",                                 //  2
    "Technology",                               //  3
    "General",                                  //  4
    "Entertainment",                            //  5
    "Health",                                   //  6
    "Science",                                  //  7
    "Sports",                                   //  8
    "Wikipedia random item",                    //  9
    "Stock information from Twelve Data",       // 10
    "Weather information",                      // 11
    "Youtube",                                  // 12
    "User defined message",                     // 13
    "IP Address",                               // 14
    "No messages",                              // 15
    "- Reset"                                   // 16
  } ;
#endif

#define menuItemDefault    0
#define menuItemNews       1                    // 2 to 8 are news categories
#define menuItemWiki       9
#define menuItemStock     10
#define menuItemWeather   11
#define menuItemYouTube   12
#define menuItemUser      13
#define menuItemIP        14
#define menuItemNoMess    15
#define menuItemReset     16

const String menuNewsApi[] { "", "&category=business", "&category=technology", "&category=general", "&category=entertainment", "&category=health", "&category=science", "&category=sports" } ;

int menuItem0 = menuItemDefault;                // @EB-share default menu selection
int menuReturnDelay = 10000;                    // @EB-share delay before the menu exits

int prevMenuItem0 = menuItem0;
int menuLen = FN_ARRAY_SIZE(menu);
int menuNewsCat = 0;

/* time server */
int timeServerDelay = 1000;                     // delay for the time server to reply
int timeServerPasses = 4;                       // number of tries to connect to the time server before timing out
boolean timeServerConnected = false;            // is set to true when the time is read from the server

unsigned int localPort = 2390;                  // local port to listen for UDP packets
IPAddress timeServerIP;                         // IP address of random server
const char* ntpServerName = "pool.ntp.org";     // server pool
byte packetBuffer[48];                          // buffer to hold incoming and outgoing packets
int timeZoneoffsetGMT = d2d_timezone * 3600;    // offset from Greenwich Meridan Time
boolean DST = false;                            // daylight saving time
WiFiUDP clockUDP;                               // initialize a UDP instance

/* OTA (over the air update) */
const char * ota_hostname = "LED-Matrix";       // name of the board in the Arduino IDE port list
const char * ota_password = "";                 // OTA password, "" = no password (recommended: set one!)
int ota_lastPercent = -1;

/* web server */
WiFiServer webServer(80);
int webpageRefreshTime = 15;                    // @EB-share delay time before the webserver page will auto refresh

/* Parola */
#define BUF_SIZE 500                            // @EB-share buffer size for zone 2

char pd_message0[9] = { "" };                   // message buffer zone 0 (time)
char pd_message1[20] = { "" };                  // message buffer zone 1
char pd_message2[BUF_SIZE] = { "" };            // message buffer zone 2
char tmpBuffer[BUF_SIZE] = { "" };

//char pd_messageUser[BUF_SIZE] = { "--- set your message here ---" }; // @EB-share
char pd_messageUser[BUF_SIZE] = { "* 16x 8x8-LED-Matrix-Display mit ESP32 Board - Hans Schneider - Eynatten *" }; // @EB-share

char pd_url[BUF_SIZE] = { "" };                 // url (for newsapi and wikipedia)

uint8_t degC[] = { 6, 3, 3, 56, 68, 68, 68 };   // Deg C character
uint8_t degF[] = { 6, 3, 3, 124, 20, 20, 4 };   // Deg F character
uint8_t degCascii = 0x8F;
uint8_t degFascii = 0x90;

int pd_brightness = 3;                          // @EB-share brightness (0-15)
int scrollSpeedSetup = 20;                      // @EB-share frame delay setup
int scrollSpeedMain = 40;                       // @EB-share frame delay main loop
int scrollPause = 1500;                         // @EB-share delay after displaying the message (in milliseconds)
textEffect_t scrollEffect = PA_SCROLL_LEFT;     // @EB-share default effect
textPosition_t scrollAlign = PA_CENTER;         // @EB-share default align
textEffect_t zone1ScrollEffect = PA_SCROLL_UP;  // @EB-share default effect
int zone1Pause = 10000;                         // @EB-share delay after displaying the zone 1 message (in milliseconds)

/* general */
boolean tempCelsius = true;                     // @EB-setup set false for Fahrenheit

boolean colonFlag = true;

boolean ml = true;

static uint8_t loopCounter1 = 0;
static uint8_t loopCounter2 = 0;
static uint32_t lastZone0Time = 0;
static uint32_t lastZone1Time = 0;

//
// Debug output
//

// Prints a message to the serial monitor. The special display characters for degree C/F are replaced by plain text.
void debugPrintln(const char * msg) {
  for (const char * p = msg; *p != '\0'; p++) {
    if ((uint8_t)*p == degCascii)
      Serial.print("°C");
    else if ((uint8_t)*p == degFascii)
      Serial.print("°F");
    else
      Serial.print(*p);
  }
  Serial.println();
}

//
// Setup
//

void setup() {
  #ifdef DEBUG
    Serial.begin(57600);                           // for debugging
    Serial.println("*********************************");
    Serial.println("Setup...");
  #endif

  // buzzer: with ESP32 core 3.x the ledc channel is set up in playBuzzer() (ledcAttach)

  pinMode(RE_SWITCH, INPUT_PULLUP);               // setup the encoder button as input high 

  #ifdef LS_ACTIVE
    checkLightSensor();
  #endif

  setupPD();                                      // start the Parola display

  bme.begin(bme_address);                         // start the BME280 sensor

  connectToWifi();                                // connect to Wifi

  if (WiFi.status() == WL_CONNECTED) {
    getTimeFromServer();                          // connect to the timeserver and get the local time
    setupOTA();                                   // start OTA update

  #ifdef WEBSERVER
    webServer.begin();
    #ifdef DEBUG
      Serial.println("Webserver gestartet");
    #endif
  #endif
  }
  
  PD.setSpeed(2, scrollSpeedMain);
}

//
// Main loop
//

void loop() { 
  ArduinoOTA.handle();                            // OTA update
  #ifdef DEBUG
    if (ml == true) {
      Serial.println("");
      Serial.println("Main-Loop...");
      ml = false;
    }
  #endif
    
  if ((millis() - lastZone0Time >= 1000)) {       // wait for 1 second before displaying the time
    displayTime();
    lastZone0Time = millis();
  }

  if ((millis() - lastZone1Time >= zone1Pause)) { // display the zone 1 animation after a pause
    lastZone1Time = millis();

    switch (loopCounter1) {
      case 0:     displayDateShort();           loopCounter1++;   break;            // display short date
      case 1:     displayTemp();                loopCounter1++;   break;            // display temperature
      case 2:     displayHumidity();            loopCounter1++;   break;            // display humidity
      case 3:     displayPressure();            loopCounter1 = 0; break;            // display pressure
    }
  }

  if (readRotEnc() != 0) {                                                          // if the rotary encoder is turned go to the menu
    selectMenu0();
    if (menuItem0 == menuItemReset)                                                 // reset the ESP
      ESP.restart();
      
    if (menuItem0 != prevMenuItem0) {
      na_bufIndex = 0;
      menuNewsCat = 0;
      loopCounter2 = 0;
      prevMenuItem0 = menuItem0;
    }
  } else if (readRotEncSwitch() == true)                                            // if the rotary encoder is pushed go to the next item to display
    resetDisplayZone2();

  #ifdef WEBSERVER
    checkWebAccess();                                                               // display the website and check for input
  #endif

  if (WiFi.status() != WL_CONNECTED) {                                              // if there is no wifi connection reset after 2 minutes to try to reconnect
    if (millis() > (2 * 60000)) {
      PD.setPause(2, 0);
      displayMessage(msgResetting);
      ESP.restart();
    }
  } else if (menuItem0 != menuItemNoMess) {                                         // only display if menu item 'No messages' is not selected
    if (PD.getZoneStatus(2)) {                                                      // display the next item when the animation of the current item has finished
      sprintf(pd_url, "");                                                          // reset the url

#ifdef DEBUG
      if (loopCounter2 == 0) {
        Serial.println("");
        Serial.println(pd_message0);
      }
#endif

      if (menuItem0 == menuItemDefault) {                                           // default setting, loop trough all items
        switch (loopCounter2) {
          case 0:     displayDate();            loopCounter2++; break;              // display date
          case 1:     displaySunrise();         loopCounter2++; break;              // display sunrise time
          case 2:     displaySunset();          loopCounter2++; break;              // display sunset time
          case 3:     displayWeatherData();     loopCounter2++; break;              // 1st loop current weather, 2nd loop weather forecast
          case 4:     displayNewsapiData();     loopCounter2++; break;              // display newsapi items
          case 5:     displayStockData();       loopCounter2++; break;              // display stock data
          case 6:     displayWikipedia();       loopCounter2++; break;              // display a random Wikipedia item
          case 7:     displayYT();              loopCounter2++; break;              // display YouTube          
          default:    loopCounter2 = 0;
        }

      } else {
          if (loopCounter2 == 10)
            displayDate();
          else {
            switch (menuItem0) {
              case menuItemUser:      displayUserMessage();  break;                 // user defined message (or posted on the webserver)
              case menuItemIP:        displayIP();           break;                 // only show IP
              case menuItemYouTube:   displayYT();           break;                 // only show YouTube
              case menuItemWeather:   displayWeatherData();  break;                 // only show weather data
              case menuItemStock:     displayStockData();    break;                 // only show stock data
              case menuItemWiki:      displayWikipedia();    break;                 // only show Wikipedia
              
              default:                                                              // only show news                  
                menuNewsCat = menuItem0 - 1;
                displayNewsapiData();
            }
          }
        loopCounter2 = (++loopCounter2) % 11;                                       // show 10 items and then display the date again
      }
      
      #ifdef CONVERT_UTF8
        if (menuItem0 != menuItemUser)                                              // don't do a double conversion of the webserver text, it will erase the UTF characters
          utf8AsciiStr(pd_message2).toCharArray(pd_message2, BUF_SIZE);             // convert UTF8 characters
      #endif
    }
  }

  PD.displayAnimate();

  #ifdef LS_ACTIVE
    if (millis() - ls_lastTime > ls_delay)                                           // check the light sensor every quarter second
    {
      checkLightSensor();
      ls_lastTime = millis();
    }
  #endif
}

//
// Display functions
//

void setupPD() {
  PD.begin(MAX_ZONES);                          // start the Parola display

  PD.setZone(0, 0, 3);                          // zone 0 time
  PD.setZone(1, 4, 7);                          // zone 1 date, temperature, humidity
  PD.setZone(2, 8, MAX_DEVICES - 1);            // zone 2 messages

  PD.setFont(0, numeric7Seg);                   // set numeric font for the time

#ifdef CONVERT_UTF8
  PD.setFont(2, ExtASCII);                      // Parola font set with UTF8 support
#endif

  PD.setIntensity(pd_brightness);               // brightness (0-15)
  PD.setInvert(0, false);                       // invert false (text on, background off)
  PD.setInvert(1, false);                       // invert false (text on, background off)
  PD.setInvert(2, false);                       // invert false (text on, background off)

  PD.displayZoneText(0, pd_message0, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
  PD.displayZoneText(1, pd_message1, PA_CENTER, scrollSpeedMain, scrollPause, zone1ScrollEffect, PA_NO_EFFECT);
  PD.displayZoneText(2, pd_message2, scrollAlign, scrollSpeedSetup, scrollPause, scrollEffect, scrollEffect);

  PD.addChar(degCascii, degC);
  PD.addChar(degFascii, degF);
}

void checkLightSensor()
  {
    int tmpValue;

    tmpValue = analogRead(LS_PIN);
    tmpValue = tmpValue - ls_corr;
    tmpValue = map(tmpValue, 0, 4000, ls_minValue, ls_maxValue);  // map(value, fromLow, fromHigh, toLow, toHigh)

    if (abs(tmpValue - pd_brightness) >= ls_triggerStep) {
      if (tmpValue < pd_brightness)
        pd_brightness--;      
      else
        pd_brightness++;
      if (pd_brightness < 0)
        pd_brightness = 0;
      PD.setIntensity(pd_brightness);
      
    #ifdef DEBUG
      Serial.print("Brightness gesetzt auf ");
      Serial.println(pd_brightness);
    #endif
    
  }
}

void displayMessage(char * message)
  {
    snprintf(pd_message2, sizeof(pd_message2), "%s", message);

    #ifdef DEBUG
      debugPrintln(pd_message2);
    #endif

    #if !defined (DEBUG_FAST)
      PD.displayReset(2);
      while (!PD.getZoneStatus(2))
        PD.displayAnimate();
    #endif
  }

void displayTime() 
  {
    time_t t = now();

    if (hour(t) == 3 && minute(t) == 0)           // at 03:00 get the current time from the timeserver for readjusting and rereading DST
      getTimeFromServer();

    snprintf(pd_message0, sizeof(pd_message0), "%02d%c%02d", hour(t), (colonFlag ? ':' : ' '), minute(t));
    PD.displayReset(0);

    colonFlag = !colonFlag;
  }

void displayDateShort()
  {
    time_t t = now();
    String monthStr = monthAsStringShort(month(t));
    snprintf(pd_message1, sizeof(pd_message1), "%d %s", day(t), monthStr.c_str());
    PD.displayReset(1);
    
    #ifdef DEBUG
      debugPrintln(pd_message1);
    #endif
  }

void displayTemp()
  {
    float bmeTemp = bme.readTemperature();
    bmeTemp = bmeTemp + bmeOffset;
    if (tempCelsius)
      sprintf(pd_message1, "%2.1f%c", bmeTemp, degCascii);
    else
    {
      bmeTemp = (bmeTemp * 9 / 5) + 32;
      sprintf(pd_message1, "%2.1f%c", bmeTemp, degFascii);
    }

    #ifdef DEBUG
      debugPrintln(pd_message1);
    #endif
    PD.displayReset(1);
  }

void displayHumidity()
  {
    float bmeHumidity = bme.readHumidity();
    sprintf(pd_message1, "%2.0f%% rh", bmeHumidity);
  
    #ifdef DEBUG
      debugPrintln(pd_message1);
    #endif
    PD.displayReset(1);
  }

void displayPressure()
  {
    float bmePressure = bme.readPressure() / 100.0f;
    sprintf(pd_message1, "%4.0f h", bmePressure); // hPa doesn't fit...
  
    #ifdef DEBUG
      debugPrintln(pd_message1);
    #endif
    PD.displayReset(1);
  }

void displayDate()
  {
    time_t t = now();
    String dayStr = dayAsString(weekday(t));
    String monthStr = monthAsString(month(t));
    sprintf(pd_message2, "%s %d %s %04d", dayStr.c_str(), day(t), monthStr.c_str(), year(t));
    PD.displayReset(2);

    #ifdef DEBUG
      debugPrintln(pd_message2);
    #endif
  }

void displaySunrise()
  {
    time_t t = now();
    char d2dSunrise[] = "00:00";

    Dusk2Dawn d2d(d2d_longitude, d2d_latitude, d2d_timezone);
    Dusk2Dawn::min2str(d2dSunrise, d2d.sunrise(year(t), month(t), day(t), DST));
    sprintf(pd_message2, "%s: %s %s", d2d_City, msgSunrise, d2dSunrise);
    PD.displayReset(2);

    #ifdef DEBUG
      debugPrintln(pd_message2);
    #endif
}

void displaySunset()
  {
    time_t t = now();
    char d2dSunset[] = "00:00";

    Dusk2Dawn d2d(d2d_longitude, d2d_latitude, d2d_timezone);
    Dusk2Dawn::min2str(d2dSunset, d2d.sunset(year(t), month(t), day(t), DST));
    sprintf(pd_message2, "%s: %s %s", d2d_City, msgSunset, d2dSunset);
    PD.displayReset(2);
        
    #ifdef DEBUG
      debugPrintln(pd_message2);
    #endif
  }

void displayUserMessage()
  {
    strcpy(pd_message2, pd_messageUser);
    PD.displayReset(2);

    #ifdef DEBUG
      debugPrintln(pd_message2);
    #endif
  }

void displayIP() 
  {
    sprintf(pd_message2, "%s (%d dBm) %s %s", msgWifiConnected, WiFi.RSSI(), msgWifiTo, WiFi.localIP().toString().c_str());
    PD.displayReset(2);

  #ifdef DEBUG
    debugPrintln(pd_message2);
  #endif
  }

void otaShow(const char * txt)                  // static text in zone 2 during the update
  {
    strncpy(pd_message2, txt, BUF_SIZE - 1);
    pd_message2[BUF_SIZE - 1] = 0;
    PD.displayZoneText(2, pd_message2, PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);
    PD.displayReset(2);
    PD.displayAnimate();
  }

void setupOTA()
  {
    ArduinoOTA.setHostname(ota_hostname);
    if (strlen(ota_password) > 0) ArduinoOTA.setPassword(ota_password);

    ArduinoOTA.onStart([]() {
      ota_lastPercent = -1;
      otaShow("OTA");
      #ifdef DEBUG
        Serial.println("OTA: Update gestartet");
      #endif
    });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
      if (total == 0) return;
      int percent = progress / (total / 100);
      if (percent > 100) percent = 100;
      if (percent != ota_lastPercent) {          // update display only when the value changes
        ota_lastPercent = percent;
        char t[16];
        snprintf(t, sizeof(t), "OTA %d%%", percent);
        otaShow(t);
      }
    });
    ArduinoOTA.onEnd([]() {
      otaShow("OTA OK");
      #ifdef DEBUG
        Serial.println("OTA: Update beendet, Neustart");
      #endif
    });
    ArduinoOTA.onError([](ota_error_t error) {
      #ifdef DEBUG
        Serial.printf("OTA: Fehler %u\n", error);
      #endif
      PD.displayZoneText(2, pd_message2, scrollAlign, scrollSpeedMain, scrollPause, scrollEffect, scrollEffect);
      resetDisplayZone2();
    });

    ArduinoOTA.begin();
    #ifdef DEBUG
      Serial.print("OTA bereit, Hostname: ");
      Serial.println(ota_hostname);
    #endif
  }

void resetDisplayZone2()
  {
    strcpy(pd_message2, "");
    PD.displayClear(2);
    PD.displayReset(2);
  }

//
// menu functions
//

void selectMenu0()
  {
    #ifdef DEBUG
      Serial.println("Menu aufrufen");
    #endif

    int reResult;
    int lastReResult = 0;
    int menuStartTime = millis();
    bool reSwitchPressed = false;

    PD.displayZoneText(2, pd_message2, PA_LEFT, scrollSpeedSetup, scrollPause, PA_PRINT, PA_CLOSING);
    displayMenuItem0();

  do
  {
    reResult = readRotEnc();

    if (reResult > 0) {             // down
      --menuItem0;
      if (menuItem0 < 0)
        menuItem0 = FN_ARRAY_SIZE(menu) - 1;
      PD.displayZoneText(2, pd_message2, PA_LEFT, scrollSpeedSetup, scrollPause, PA_SCROLL_DOWN, PA_SCROLL_UP);

    } else if (reResult < 0) {      // up
      menuItem0 = (++menuItem0) % FN_ARRAY_SIZE(menu);
      PD.displayZoneText(2, pd_message2, PA_LEFT, scrollSpeedSetup, scrollPause, PA_SCROLL_UP, PA_SCROLL_DOWN);
    }

    if (reResult != 0) {
      menuStartTime = millis();
      displayMenuItem0();
      lastReResult = reResult;
    } else {
      if (PD.getZoneStatus(2)) {
        if (lastReResult < 0)
          PD.setTextEffect(2, PA_SCROLL_LEFT, PA_SCROLL_UP);
        else
          PD.setTextEffect(2, PA_SCROLL_LEFT, PA_SCROLL_DOWN);
        PD.displayReset(2);
      }
    }

    reSwitchPressed = readRotEncSwitch();

    if (millis() - lastZone0Time >= 1000) {
      displayTime();
      lastZone0Time = millis();
    }

    PD.displayAnimate();

  } while ((millis() - menuStartTime < menuReturnDelay) && reSwitchPressed == false);

  if (reSwitchPressed == true) {
    strcpy(pd_message2, msgSelected);
    PD.displayZoneText(2, pd_message2, PA_LEFT, scrollSpeedSetup, 1000, PA_PRINT, PA_NO_EFFECT);
    while (!PD.getZoneStatus(2))
      PD.displayAnimate();

      #ifdef DEBUG
        debugPrintln(pd_message2);
      #endif
  } else
    menuItem0 = prevMenuItem0;

  resetDisplayZone2();
  PD.displayZoneText(2, pd_message2, scrollAlign, scrollSpeedMain, scrollPause, scrollEffect, scrollEffect);

  #ifdef DEBUG
    Serial.println("Menu beenden");
  #endif
}

void displayMenuItem0() {
  sprintf(pd_message2, "%2d %s", menuItem0, menu[menuItem0].c_str());

#ifdef CONVERT_UTF8
  utf8AsciiStr(pd_message2).toCharArray(pd_message2, BUF_SIZE);
#endif
 
  PD.displayReset(2);

  #ifdef DEBUG
    Serial.print("Menu: ");
    debugPrintln(pd_message2);
  #endif
}

int readRotEnc() {
  int reCurrentPos;
  int reResult = 0;

  RE_encoder.tick();

  reCurrentPos = RE_encoder.getPosition();
  if (reCurrentPos < reLastPos)
    reResult = -1;
  else if (reCurrentPos > reLastPos)
    reResult = 1;

  reLastPos = reCurrentPos;
  return reResult;
}

bool readRotEncSwitch() {
  int reSwitchState = digitalRead(RE_SWITCH);
  if (reSwitchState == LOW && reLastSwitchState == HIGH) {
    reLastSwitchState = reSwitchState;
    return true;
  }
  reLastSwitchState = reSwitchState;
  return false;
}

//
// web server
//

uint32_t restartAt = 0;                                                     // time for a delayed restart (set by the web interface), 0 = none

// Collects the output of print/println in a String, so the web page can be sent to the browser in one piece
// (many small writes make the display stutter, because every write may wait for the browser).
class PageBuffer : public Print {
  public:
    String s;
    size_t write(uint8_t c) { s += (char)c; return 1; }
    size_t write(const uint8_t * buf, size_t n) { s.concat((const char *)buf, n); return n; }
};

void checkWebAccess() {
  String currentLine = "";
  char oldMessage[BUF_SIZE] = { "" };
  char c;
  int customText, endOfText;  
  if (restartAt != 0 && (int32_t)(millis() - restartAt) >= 0)               // delayed restart requested by the web interface
    ESP.restart();

  WiFiClient client = webServer.available();

  if (!client)
    return;
    
  #ifdef DEBUG
    Serial.println("Webserver: Client verbunden");
  #endif

  strcpy(oldMessage, pd_message2);
  
  for (int i = 0; i < BUF_SIZE; i++) {
    if (oldMessage[i] == '\0') break;
    if (oldMessage[i] == degCascii) oldMessage[i] = 'C';                    // replace Celsius symbol with °C for web page
  }
  
  for (int i = 0; i < BUF_SIZE; i++) {
    if (oldMessage[i] == '\0') break;
    if (oldMessage[i] == degFascii) oldMessage[i] = 'F';                    // replace Fahrenheit symbol with °F for web page
  }
  
  uint32_t webLastData = millis();                                          // time of the last received byte
  bool redirectHome = false;                                                // true after an action: answer with a redirect to "/", so a browser refresh does not repeat the action

  while (client.connected()) {
    if (client.available()) {
      webLastData = millis();
      c = client.read();

      if (c == '\n') {
        
        #ifdef DEBUG
          if (currentLine.indexOf("GET /") >= 0) {
            Serial.print("Webserver Client Anfrage: ");
            Serial.println(currentLine);
          }
        #endif

        // check the GET statemnt

        bool isAction = true;

        customText = currentLine.indexOf("GET /?customtext=");
        if (customText >= 0) {
          endOfText = currentLine.indexOf("HTTP") - 1;
          parseGet((customText + 17), endOfText, currentLine).toCharArray(pd_messageUser, BUF_SIZE);

          #ifdef DEBUG
            Serial.print("Webserver: Benutzertext: ");
            Serial.println(pd_messageUser);
          #endif
          strcpy(oldMessage, pd_messageUser);
          menuItem0 = menuItemUser;
          loopCounter2 = 0;
          resetDisplayZone2();
          
          #ifdef BUZZER
            playBuzzer();
          #endif

        } else if (currentLine.indexOf("GET /nextItem") >= 0)
          resetDisplayZone2();
        else if (currentLine.indexOf("GET /carousel") >= 0)
          menuItem0 = menuItemDefault;
        else if (currentLine.indexOf("GET /nomessages") >= 0) {
          resetDisplayZone2();
          menuItem0 = menuItemNoMess;
        } else if (currentLine.indexOf("GET /youtube") >= 0)
          menuItem0 = menuItemYouTube;
        else if (currentLine.indexOf("GET /weather") >= 0)
          menuItem0 = menuItemWeather;
        else if (currentLine.indexOf("GET /stock") >= 0)
          menuItem0 = menuItemStock;
        else if (currentLine.indexOf("GET /wikipedia") >= 0)
          menuItem0 = menuItemWiki;
        else if (currentLine.indexOf("GET /reset") >= 0)
          restartAt = millis() + 3000;                                          // restart in 3 seconds, so the browser can still load the page
        else
          isAction = false;

        if (isAction)
          redirectHome = true;
      
        // display the web page
        if (currentLine.length() == 0) {
          if (redirectHome) {                                                   // after an action: send the browser back to "/" (the address bar then no longer shows the action)
            client.print("HTTP/1.1 303 See Other\r\nLocation: /\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            client.flush();
            #ifdef DEBUG
              Serial.println("Webserver: Weiterleitung auf /");
            #endif
            break;
          }

          #ifdef DEBUG
           Serial.println("Webseite anzeigen");
          #endif

          PageBuffer page;
          page.s.reserve(4000);

          page.println("HTTP/1.1 200 OK");
          page.println("Content-type:text/html");
          page.println("Connection: close");
          page.println();
        
          // display the HTML web page
          page.println("<!DOCTYPE html><html>");
          page.println("<head>");
          page.println("<meta http-equiv=\"Content-Type\" content=\"text/html;charset=ISO-8859-1\">");
          page.print("<meta http-equiv=\"refresh\" content=\"");
          page.print(webpageRefreshTime);
          page.print(";http://");
          page.print(WiFi.localIP());
          page.println("\" >");
          page.println("<style>html { font-family: Helvetica; margin: 0px 25%; text-align: center; } body { background-color: #EEEEEE; }");
          page.println(".button { background-color: #4CAF50; border: none; color: white; padding: 6px 16px;");
          page.println("text-decoration: none; font-size: 14px; font-weight: bold; margin: 4px; cursor: pointer;}");
          page.println("</style>");
          page.println("</head>");
        
          page.println("<body>");
          page.println("<h2>LED Message Board Web Interface</h2>");
          if (restartAt != 0)
            page.println("<p><b>ESP32 wird neu gestartet ...</b></p>");
          page.println("<p>Zuletzt angezeigt: </p>");
          page.println("<font color=\"red\"><b><p>");

          if (strlen(pd_url) == 0)
            page.println(oldMessage);
          else {
            page.print("<a href=\"");
            page.print(pd_url);
            page.print("\" target=\"_blank\">");
            page.print(oldMessage);
            page.println("</a>");
          }
            
          page.println("</b></p></font><br>");
          
          page.println("<form action=\"/\" method=\"get\">");
          page.println("<br><br>Geben Sie Ihren Text ein und klicken Sie 'Senden'<br><br>");
          page.println("<INPUT type=\"text\" size=\"60\" name=\"customtext\"<br>");
          page.println("<INPUT type=\"submit\" value=\"Senden\">");
          page.println("</form><br>");

          page.print("<p>");
          page.println("<a href=\"/nextItem\"><button class=\"button\">N&auml;chste Anzeige</button></a>");
          page.println("<a href=\"/carousel\"><button class=\"button\">Standard Zyklus</button></a>");
          page.println("<a href=\"/wikipedia\"><button class=\"button\">Wikipedia</button></a>");
          page.println("<a href=\"/weather\"><button class=\"button\">Wetter</button></a>");
          page.println("<a href=\"/stock\"><button class=\"button\">B&ouml;rseninfo</button></a>");
          page.print("</p><p>");
          page.println("<a href=\"/youtube\"><button class=\"button\">Youtube</button></a>");
          page.println("<a href=\"/\"><button class=\"button\">Refresh</button></a>");
          page.println("<a href=\"/nomessages\"><button class=\"button\">Keine Nachrichten</button></a>");
          page.println("<a href=\"/reset\"><button class=\"button\">ESP32 Reset</button></a>");
          page.print("<p>");
          
          page.println("</body></html>");
          page.println();

          client.print(page.s);                                                // send the whole page at once

          break;
        } else
          currentLine = "";

      } else if (c != '\r')
        currentLine += c;
    } else {
      // nothing received (browsers open empty connections in advance): don't block the display
      if (millis() - webLastData > 2000) {                                  // give up after 2 seconds
        #ifdef DEBUG
          Serial.println("Webserver: Zeitüberschreitung, leere Verbindung wird geschlossen");
        #endif
        break;
      }
      if (millis() - lastZone0Time >= 1000) {                               // keep the clock running
        displayTime();
        lastZone0Time = millis();
      }
      PD.displayAnimate();                                                  // keep the scrolling text running
    }
  }
 
  client.stop();

  #ifdef DEBUG
    Serial.println("Webserver: Client getrennt");
  #endif
}

//
// http(s) + json helper functions (ArduinoJson 7)
//

// Sends a GET request (HTTP/1.0, so the server does not use chunked encoding).
void sendGet(Client &client, const char * host, const String &path) {
  client.print(String("GET ") + path + " HTTP/1.0\r\n" +
               "Host: " + host + "\r\n" +
               "User-Agent: ESP32-LEDBoard/1.0\r\n" +                       // Wikipedia rejects requests without a user agent
               "Accept: application/json\r\n" +
               "Connection: close\r\n\r\n");

  #ifdef DEBUG
    Serial.println(String("GET https://") + host + path);
  #endif
}

// Reads everything the server sends until the connection is closed
// (or until nothing has arrived for httpTimeout milliseconds).
bool readAll(Client &client, String &out) {
  out = "";
  unsigned long lastData = millis();
  uint8_t buf[256];

  while (client.connected() || client.available()) {
    int n = client.available();
    if (n > 0) {
      n = client.read(buf, (n < (int)sizeof(buf)) ? n : (int)sizeof(buf));
      if (n > 0) {
        out.concat((const char *)buf, n);
        lastData = millis();
      }
    } else {
      if (millis() - lastData > httpTimeout)
        break;
      delay(5);
    }
  }
  return out.length() > 0;
}

// Sends the request, reads the complete answer and parses the JSON body.
// 'filter' limits what is stored in 'doc' (saves heap memory).
// If the answer is incomplete or cannot be parsed, a second attempt is made with a new connection.
// 'client' must already be connected to host:port.
bool fetchJson(Client &client, const char * host, uint16_t port, const String &path, JsonDocument &doc, JsonDocument &filter) {
  for (int attempt = 0; attempt < 2; attempt++) {
    if (attempt > 0) {
      #ifdef DEBUG
        Serial.println("Zweiter Versuch");
      #endif
      client.stop();
      delay(1000);
      doc.clear();
      if (!client.connect(host, port))
        continue;
    }

    sendGet(client, host, path);

    String response;
    readAll(client, response);
    client.stop();

    int headerEnd = response.indexOf("\r\n\r\n");
    if (headerEnd < 0) {
      #ifdef DEBUG
        Serial.println("Keine vollständige HTTP-Antwort erhalten");
      #endif
      continue;                                                  // transient problem: try again
    }

    if (response.substring(9, 12) != "200") {                    // "HTTP/1.0 200 OK": e.g. 401 (key), 429 (limit): no use in trying again
      #ifdef DEBUG
        Serial.print("HTTP-Status: ");
        Serial.println(response.substring(0, response.indexOf('\r')));
      #endif
      return false;
    }

    String body = response.substring(headerEnd + 4);

    #ifdef DEBUG
      if (body.indexOf("\"Information\"") >= 0) {                // e.g. a limit message: show the headers for diagnosis
        Serial.println("Antwort-Header:");
        Serial.println(response.substring(0, headerEnd));
      }
    #endif

    response = "";                                               // free the memory

    DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter));

    if (!err)
      return true;

    #ifdef DEBUG
      Serial.print("JSON-Fehler: ");
      Serial.print(err.c_str());
      Serial.print(" (");
      Serial.print(body.length());
      Serial.println(" Bytes empfangen)");
    #endif
  }

  return false;
}

// corrections of the german openweathermap texts (as before)
void fixWeatherText(String &s) {
  s.replace("regen", "Regen");
  s.replace("NieselRegen", "Nieselregen");
  s.replace("wolken", "Wolken");
  s.replace("Wolkenbedeckt", "wolkenbedeckt");
  s.replace("Wolkenlos", "wolkenlos");
}

// corrections of source names and titles from newsapi (as before)
void fixNewsText(String &s) {
  s.replace("Www.", "www.");
  s.replace("T-online.de", "t-online.de");
  s.replace(".vip.", ".VIP.");
  s.replace("tagesschau.de","Tagesschau.de");
  s.replace("sportschau.de", "Sportschau.de");
  s.replace("SPIEGEL ONLINE", "Spiegel Online");
  s.replace("ZEIT ONLINE", "Zeit Online");
  s.replace("STERN.de", "STERN");
  s.replace("Stern.de", "stern.de");
  s.replace("FAZ.net", "FAZ");
  s.replace("Faz.net", "faz.net");
  s.replace("T3n", "t3n");
  s.replace("N-tv", "n-tv");
  s.replace("Web.de", "web.de");
  s.replace("WEB.DE", "web.de");
  s.replace("Aerztezeitung.de", "aeztezeitung.de");
  s.replace("merkur.de", "Merkur.de");
  s.replace("NACHRICHTEN", "Nachrichten");
  s.replace("Rp.", "rp.");
  s.replace("Infranken.de", "inFranken.de");
  s.replace("Ksta", "KStA"); 
}

//
// newsapi.org data
//

// Loads up to na_bufferSize articles with one request into the buffer.
// Returns the number of articles, 0 if the answer contains no articles and -1 on an error.
int loadNewsBuffer() {
  WiFiClientSecure client;
  client.setInsecure();                                             // no certificate check (the data is public, only the api key is sent)

  if (!client.connect(na_servername, na_port))
    return -1;

  String url;
  if (na_useEverything) {
    url = "/v2/everything?language=" + na_language + "&sortBy=publishedAt&pageSize=" + String(na_bufferSize) + "&page=1&domains=" + na_domains;
    if (menuNewsQuery[menuNewsCat].length() > 0)
      url += "&q=" + menuNewsQuery[menuNewsCat];
    url += "&apiKey=" + na_APIKEY;
  } else
    url = "/v2/top-headlines?country=" + na_country + "&pageSize=" + String(na_bufferSize) + "&page=1" + menuNewsApi[menuNewsCat] + "&apiKey=" + na_APIKEY;

  // only keep the fields we need (a filter with one array element applies to all elements)
  JsonDocument filter;
  filter["status"] = true;
  filter["articles"][0]["source"]["name"] = true;
  filter["articles"][0]["title"] = true;
  filter["articles"][0]["url"] = true;

  JsonDocument root;
  bool ok = fetchJson(client, na_servername, na_port, url, root, filter);
  client.stop();

  if (!ok || strcmp(root["status"] | "", "ok") != 0)
    return -1;

  int n = 0;
  for (JsonVariant article : root["articles"].as<JsonArray>()) {
    if (n >= na_bufferSize)
      break;

    String asou = article["source"]["name"] | "";
    String atit = article["title"] | "";
    String aurl = article["url"] | "";

    if (atit.length() == 0 || atit == "[Removed]")                  // NewsAPI marks deleted articles with "[Removed]"
      continue;

    fixNewsText(asou);
    fixNewsText(atit);

    na_bufSource[n] = asou;
    na_bufTitle[n] = atit;
    na_bufUrl[n] = aurl;
    n++;
  }

  #ifdef DEBUG
    Serial.print("NewsAPI: ");
    Serial.print(n);
    Serial.println(" Artikel geladen");
  #endif

  return n;
}

void displayNewsapiData() {
  if (na_APIKEY == "")
    return;

  static uint32_t lastNaTime = 0;
  const uint32_t na_interval = (na_maxCallsPerDay > 0) ? (86400000UL / na_maxCallsPerDay) : 0;

  bool bufferValid = (na_bufCount > 0 && na_bufCat == menuNewsCat);

  if (!(bufferValid && na_bufIndex < na_bufCount)) {                // buffer used up, empty or loaded for another category: load new articles
    // pause between two requests (limit of requests per day). After a change of the category only a short pause.
    uint32_t wait = (bufferValid || na_interval < 30000UL) ? na_interval : 30000UL;
    bool paused = (na_maxCallsPerDay > 0 && lastNaTime > 0 && (millis() - lastNaTime) < wait);

    if (paused) {
      #ifdef DEBUG
        Serial.println("NewsAPI: Pause zwischen zwei Abrufen (max. Aufrufe pro Tag)");
      #endif
      if (!bufferValid)
        return;                                                     // nothing to show, the carousel moves on
      na_bufIndex = 0;                                              // show the buffered articles again from the beginning
    } else {
      #ifdef DEBUG_NEWSAPI_NC                                       // while debugging display a test message so the request counter doesn't increase
        sprintf(pd_message2, "Debugging Test, hole News von Newsapi.org");
        PD.displayReset(2);
        debugPrintln(pd_message2);
        return;
      #endif

      lastNaTime = millis();

      int n = -1;
      for (int attempt = 0; attempt < 3 && n <= 0; attempt++) {     // a second attempt, NewsAPI sometimes delivers an empty list
        if (attempt > 0)
          delay(1000);
        n = loadNewsBuffer();
        if (n == 0 && !na_useEverything) {                          // top-headlines is empty: switch to /v2/everything
          na_useEverything = true;
          #ifdef DEBUG
            Serial.println("Keine Top-Headlines, wechsle zu /v2/everything");
          #endif
        }
      }

      if (n > 0) {
        na_bufCount = n;
        na_bufIndex = 0;
        na_bufCat = menuNewsCat;
      } else {
        if (na_maxCallsPerDay > 0)
          lastNaTime = millis() - na_interval + 60000UL;            // failed: try again after 60 seconds instead of waiting for the whole pause

        if (!bufferValid) {                                         // no older articles to show
          strcpy(pd_message2, msgNewsapiError);
          PD.displayReset(2);
          #ifdef DEBUG
            debugPrintln(pd_message2);
          #endif
          return;
        }
        na_bufIndex = 0;                                            // show the older articles again
      }
    }
  }

  // show the next article from the buffer
  int i = na_bufIndex++;

  snprintf(pd_url, sizeof(pd_url), "%s", na_bufUrl[i].c_str());

  if (menuItem0 == 0)                                               // the 'latest news' intro when displaying news items only
    snprintf(pd_message2, sizeof(pd_message2), "%s %s: %s", msgNews, na_bufSource[i].c_str(), na_bufTitle[i].c_str());
  else
    snprintf(pd_message2, sizeof(pd_message2), "%s: %s", na_bufSource[i].c_str(), na_bufTitle[i].c_str());

  PD.displayReset(2);

  #ifdef DEBUG
    Serial.print("Artikel ");
    Serial.print(i + 1);
    Serial.print(" von ");
    Serial.println(na_bufCount);
    debugPrintln(pd_message2);
  #endif
}

//
// weatherdata
//

void displayWeatherData() {
  if (ow_APIKEY == "")
    return;

  static bool ow_current = true;
  String url;
  WiFiClientSecure client;
  client.setInsecure();

  if (!client.connect(ow_servername, ow_port))
    return;

  String cityID = ow_cityIDs[ow_cityIDLoop];

  if (ow_current)                                                   // get current weather check weather properties at https://openweathermap.org/current
    url = "/data/2.5/weather?id=";
  else                                                              // get forecast check properties forecasts at https://openweathermap.org/forecast5
    url = "/data/2.5/forecast?id=";

  url = url + cityID + "&units=metric&cnt=1&lang=" + ow_language + "&APPID=" + ow_APIKEY;

  // only keep the fields we need
  JsonDocument filter;
  if (ow_current) {
    filter["name"] = true;
    filter["weather"][0]["description"] = true;
    filter["main"]["temp"] = true;
    filter["main"]["humidity"] = true;
    filter["clouds"]["all"] = true;
    filter["rain"] = true;
    filter["wind"] = true;
  } else {
    filter["city"]["name"] = true;
    filter["list"][0]["weather"][0]["description"] = true;
    filter["list"][0]["main"]["temp_min"] = true;
    filter["list"][0]["main"]["temp_max"] = true;
    filter["list"][0]["main"]["humidity"] = true;
    filter["list"][0]["clouds"]["all"] = true;
    filter["list"][0]["rain"] = true;
    filter["list"][0]["wind"] = true;
  }

  JsonDocument root;
  bool ok = fetchJson(client, ow_servername, ow_port, url, root, filter);
  client.stop();

  if (!ok)
    strcpy(pd_message2, msgOpenweatherFailed);

  else {
    if (ow_current) {
      String wcit = root["name"] | "";
      String wdes = root["weather"][0]["description"] | "";
      float  wtem = root["main"]["temp"] | 0.0f;
      float  whum = root["main"]["humidity"] | 0.0f;
      float  wclo = root["clouds"]["all"] | 0.0f;
      float  wrai = root["rain"]["1h"] | 0.0f;                      // current weather delivers "1h" (older data "3h")
      if (wrai == 0.0f)
        wrai = root["rain"]["3h"] | 0.0f;
      float  wwsp = root["wind"]["speed"] | 0.0f;
      int    wwde = root["wind"]["deg"] | 0;

      fixWeatherText(wdes);

      snprintf(pd_message2, sizeof(pd_message2), "%s %s: %s, %s %2.1f%c, %s %3.0f%%, %s %3.0f%%, %s %3.1fmm, %s %2.0fm/s aus %s - %s", 
        msgCurrentWeather, wcit.c_str(), wdes.c_str(), msgTemp, wtem, degCascii, msgHumidity, whum, msgClouds, wclo, msgRain, wrai, msgWind, wwsp, getWindDirection(wwde).c_str(), wcit.c_str());
    } else {
      JsonObject item = root["list"][0];

      String wcit = root["city"]["name"] | "";
      String wdes = item["weather"][0]["description"] | "";
      float  wtmi = item["main"]["temp_min"] | 0.0f;
      float  wtma = item["main"]["temp_max"] | 0.0f;
      float  whum = item["main"]["humidity"] | 0.0f;
      float  wclo = item["clouds"]["all"] | 0.0f;
      float  wrai = item["rain"]["3h"] | 0.0f;
      float  wwsp = item["wind"]["speed"] | 0.0f;
      int    wwde = item["wind"]["deg"] | 0;

      fixWeatherText(wdes);

      snprintf(pd_message2, sizeof(pd_message2), "%s %s: %s, %s %2.1f%c bis %2.1f%c, %s %3.0f%%, %s %3.0f%%, %s %3.1fmm, %s %2.0fm/s aus %s - %s", 
        msgForecast, wcit.c_str(), wdes.c_str(), msgTemp, wtmi, degCascii, wtma, degCascii, msgHumidity, whum, msgClouds, wclo, msgRain, wrai, msgWind, wwsp, getWindDirection(wwde).c_str(), wcit.c_str());
    }
  }

  PD.displayReset(2);

  #ifdef DEBUG
    debugPrintln(pd_message2);
  #endif

  ow_cityIDLoop = (++ow_cityIDLoop) % FN_ARRAY_SIZE(ow_cityIDs);

  if (ow_cityIDLoop == 0)                                           // after a loop of all cities, toggle between current weather/forecasts
    ow_current = !ow_current;
}

//
// stock data (Twelve Data)
//

void displayStockData() {
  if (td_APIKEY == "")
    return;

  static uint32_t lastTdTime = 0;
  const int idx = td_symbolIDLoop;
  const int numSymbols = FN_ARRAY_SIZE(td_symbolIDs);

  String stockID = td_symbolIDs[idx];
  String stockName = td_symbolName[idx];

  // limit the requests per day: show the last message while waiting
  if (td_maxCallsPerDay > 0 && td_cache[idx].length() > 0 && lastTdTime > 0 &&
      (millis() - lastTdTime) < (86400000UL / td_maxCallsPerDay)) {
    td_cache[idx].toCharArray(pd_message2, BUF_SIZE);
    PD.displayReset(2);
    td_symbolIDLoop = (idx + 1) % numSymbols;
    #ifdef DEBUG
      Serial.println("Twelve Data: Pause zwischen zwei Abrufen (max. Aufrufe pro Tag), zeige letzte Meldung");
      debugPrintln(pd_message2);
    #endif
    return;
  }

  WiFiClientSecure client;
  client.setInsecure();

  if (!client.connect(td_servername, td_port))
    return;

  lastTdTime = millis();

  // "SYMBOL@MIC" -> symbol and mic_code of the exchange
  String symbol = stockID;
  String mic = "";
  int at = stockID.indexOf('@');
  if (at > 0) {
    symbol = stockID.substring(0, at);
    mic = stockID.substring(at + 1);
  }

  String url = "/quote?symbol=" + symbol;
  if (mic.length() > 0)
    url += "&mic_code=" + mic;
  url += "&apikey=" + td_APIKEY;

  JsonDocument filter;
  filter["close"] = true;
  filter["previous_close"] = true;
  filter["change"] = true;
  filter["percent_change"] = true;
  filter["status"] = true;                                        // Twelve Data sends status "error" with code and message on problems
  filter["code"] = true;
  filter["message"] = true;

  JsonDocument root;
  bool ok = fetchJson(client, td_servername, td_port, url, root, filter);
  client.stop();

  #ifdef DEBUG
    Serial.print("Twelve Data Antwort: ");
    serializeJson(root, Serial);
    Serial.println();
  #endif

  if (!ok || root["close"].isNull())                              // error answer (unknown symbol, plan restriction, limit reached ...)
    strcpy(pd_message2, ((root["code"] | 0) == 429) ? msgStockLimit : msgStockFailed);
  else {
    // Twelve Data delivers all values as strings
    float scur = atof(root["close"] | "0");
    float sprc = atof(root["previous_close"] | "0");
    float scha = atof(root["change"] | "0");
    float sper = atof(root["percent_change"] | "0");

    String scch = "";
    String scpe = "";
    if (scha > 0)
      scch = "+";
    if (sper > 0)
      scpe = "+";

    sprintf(pd_message2, "%s: %s: %6.2f, %s: %6.2f, %s%4.2f, %s%2.2f%% - %s", stockName.c_str(), msgAVPrevious, sprc, msgAVCurrent, scur, scch.c_str(), scha, scpe.c_str(), sper, stockName.c_str());
    td_cache[idx] = pd_message2;
  }

  PD.displayReset(2);

  #ifdef DEBUG
    debugPrintln(pd_message2);
  #endif

  td_symbolIDLoop = (idx + 1) % numSymbols;
}

//
// Wikipedia
//

void displayWikipedia() {
  String url;
  WiFiClientSecure client;
  client.setInsecure();

  if (!client.connect(wp_servername, wp_port))
    return;

  url = "/w/api.php?format=json&utf8=&action=query&generator=random&grnnamespace=0&prop=info%7Cextracts&inprop=url&exintro&explaintext&redirects=1";

  // the page id is the (unknown) key below "pages", so use a wildcard in the filter
  JsonDocument filter;
  filter["query"]["pages"]["*"]["extract"] = true;
  filter["query"]["pages"]["*"]["fullurl"] = true;

  JsonDocument root;
  bool ok = fetchJson(client, wp_servername, wp_port, url, root, filter);
  client.stop();

  JsonObject pages = root["query"]["pages"];

  if (!ok || pages.isNull() || pages.size() == 0)
    strcpy(pd_message2, msgWikipediaFailed);
  else {
    for (JsonPair kv : pages) {                                   // only one page is returned
      String pageID = kv.key().c_str();
      String wext = kv.value()["extract"] | "";
      String wurl = kv.value()["fullurl"] | "";
      snprintf(pd_message2, sizeof(pd_message2), "Wikipedia %s: %s", pageID.c_str(), wext.c_str());
      snprintf(pd_url, sizeof(pd_url), "%s", wurl.c_str());
      break;
    }
  }

  PD.displayReset(2);

  #ifdef DEBUG
    debugPrintln(pd_message2);
  #endif
}

//
// Youtube
//

void displayYT() {
  if (yt_APIKEY == "")
    return;
  
  WiFiClientSecure client;
  client.setInsecure();

  if (!client.connect("www.googleapis.com", 443))
    return;

  String url = "/youtube/v3/channels?part=statistics&id=" + yt_CHANNELID + "&key=" + yt_APIKEY;

  JsonDocument filter;
  filter["items"][0]["statistics"] = true;

  JsonDocument root;
  bool ok = fetchJson(client, "www.googleapis.com", 443, url, root, filter);
  client.stop();

  JsonObject stats = root["items"][0]["statistics"];

  if (ok && !stats.isNull()) {
    // the YouTube API delivers the numbers as strings
    unsigned long yt_subs = strtoul(stats["subscriberCount"] | "0", NULL, 10);
    unsigned long yt_views = strtoul(stats["viewCount"] | "0", NULL, 10);
    sprintf(pd_message2, "Youtube : subscribers  %lu  views  %lu", yt_subs, yt_views);
    PD.displayReset(2);

#ifdef DEBUG
  debugPrintln(pd_message2);
#endif
  }
}


//
// network functions
//

void connectToWifi() {
  #ifdef DEBUG
    Serial.println(msgWifiConnecting);
  #endif

  int startTime = millis();

  //  WiFi.enableSTA(true);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  WiFi.begin(ssid, password);

  #if !defined (DEBUG_FAST)
    PD.setPause(2, 0);
    strcpy(pd_message2, msgWifiConnecting);
    PD.displayReset(2);
  #endif

  while (WiFi.status() != WL_CONNECTED) {
    #if !defined (DEBUG_FAST)
      PD.displayAnimate();
      if (PD.getZoneStatus(2))
        PD.displayReset(2);
    #endif
    if ((millis() - startTime) > wifiTimeout)
      break;
  }

  #if !defined (DEBUG_FAST)
    while (!PD.getZoneStatus(2))
      PD.displayAnimate();

    PD.setPause(2, scrollPause);
  #endif

  if (WiFi.status() == WL_CONNECTED) {
    #ifdef DEBUG
      Serial.print(msgWifiConnected);
      Serial.print(" (");
      Serial.print(WiFi.RSSI());
      Serial.print(" dBm) ");
      Serial.print(msgWifiTo);
      Serial.print(" ");
      Serial.println(WiFi.localIP().toString().c_str());
    #endif
    #if !defined (DEBUG_FAST)
      sprintf(pd_message2, "%s (%d dBm) %s %s", msgWifiConnected, WiFi.RSSI(), msgWifiTo, WiFi.localIP().toString().c_str());
    #endif
  } else {
    #ifdef DEBUG
      Serial.println(msgWifiFailed);
    #endif
    #if !defined (DEBUG_FAST)
      strcpy(pd_message2, msgWifiFailed);
    #endif
  }

  #if !defined (DEBUG_FAST)
    PD.displayReset(2);
    while (!PD.getZoneStatus(2))
      PD.displayAnimate();
  #endif
}

void getTimeFromServer() {
  int connectStatus = 0, i = 0;
  unsigned long unixTime;
  clockUDP.begin(localPort);

  while (i < timeServerPasses && !connectStatus) {
    displayMessage(msgConnectToTimeserver);

    WiFi.hostByName(ntpServerName, timeServerIP);
    sendNTPpacket(timeServerIP);
    delay(timeServerDelay / 2);
    connectStatus = clockUDP.parsePacket();
    delay(timeServerDelay / 2);
    i++;
  }

  if (connectStatus) {
    timeServerConnected = true;
    clockUDP.read(packetBuffer, 48);

    // the timestamp starts at byte 40 of the received packet and is four bytes, or two words, long.
    unsigned long highWord = word(packetBuffer[40], packetBuffer[41]);
    unsigned long lowWord = word(packetBuffer[42], packetBuffer[43]);
    // the timestamp is in seconds from 1900, add 70 years to get Unixtime
    unixTime = (highWord << 16 | lowWord) - 2208988800 + timeZoneoffsetGMT;
    setTime(unixTime);

    checkDST();
    if (DST) {
      unixTime = unixTime + 3600;
      setTime(unixTime);
      displayMessage(msgDSTon);
    } else
      displayMessage(msgDSToff);
  } else
    displayMessage(msgTimeserverFailed);

  strcpy(pd_message2, "");
}

void sendNTPpacket(IPAddress& address) {
  memset(packetBuffer, 0, 48);
  packetBuffer[0] = 0b11100011;                 // LI, Version, Mode
  packetBuffer[1] = 0;                          // Stratum, or type of clock
  packetBuffer[2] = 6;                          // Polling Interval
  packetBuffer[3] = 0xEC;                       // Peer Clock Precision
  // 8 bytes of zero for Root Delay & Root Dispersion
  packetBuffer[12]  = 49;
  packetBuffer[13]  = 0x4E;
  packetBuffer[14]  = 49;
  packetBuffer[15]  = 52;

  clockUDP.beginPacket(address, 123);           // NTP requests are to port 123
  clockUDP.write(packetBuffer, 48);
  clockUDP.endPacket();
}

//
// date functions
//

String dayAsString(int dayNum) {
#ifdef LOCAL_LANG // @EB-share
  String days[] { "Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag" };
#else
  String days[] { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" } ;
#endif

  if (dayNum >= 1 && dayNum <= 7)
    return days[dayNum - 1];
  else
    return "";
}

String monthAsStringShort(int monthNum) {
#ifdef LOCAL_LANG // @EB-share
  String months[] { "Jan", "Feb", "Mar", "Apr", "Mai", "Jun", "Jul", "Aug", "Sep", "Okt", "Nov", "Dez" };
#else
  String months[] { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
#endif

  if (monthNum >= 1 && monthNum <= 12)
    return months[monthNum - 1];
  else
    return "";
}

String monthAsString(int monthNum) {
#ifdef LOCAL_LANG // @EB-share
  String months[] { "Januar", "Februar", "Maerz", "April", "Mai", "Juni", "Juli", "August", "September", "Oktober", "November", "Dezember" };
#else
  String months[] { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
#endif

  if (monthNum >= 1 && monthNum <= 12)
    return months[monthNum - 1];
  else
    return "";
}

String getWindDirection (int degrees) {
  // 16 sectors of 22.5 degrees, sector 0 (north) is centered on 0 degrees
  int sector = ((int)((degrees + 11.25f) / 22.5f)) % 16;

#ifdef LOCAL_LANG // @EB-share
  String windDir[] {
    "Nord", "Nord-Nordost", "Nordost", "Ost-Nordost", "Ost", "Ost-Südost", "Südost", "Süd-Südost",
    "Süd", "Süd-Südwest", "Südwest", "West-Südwest", "West", "West-Nordwest", "Nordwest", "Nord-Nordwest"
  };
#else
  String windDir[] {
    "north", "north-northeast", "northeast", "east-northeast", "east", "east-southeast", "southeast", "south-southeast",
    "south", "south-southwest", "southwest", "west-southwest", "west", "west-northwest", "northwest", "north-northwest"
  };
#endif

  return windDir[sector];
}

//
// other functions
//

void checkDST() {
  time_t t = now();
  int y = year(t) - 2000;                       // subtract 2000 from the year
  int x1 = (y + y / 4 - 2) % 7;                 // identifies Sunday offset for March
  int x2 = (y + y / 4 + 2) % 7;                 // identifies Sunday offset for October

  // DST: begins last Sunday of March 02:00
  if ((month(t) == 3) && (day(t) == (31 - x1)) && (hour(t) >= 2))
    DST = true;
  if (((month(t) == 3) && (day(t) > (31 - x1))) || (month(t)  > 3))
    DST = true;

  // DST: ends last Sunday of Oct 02:00
  if ((month(t) == 10) && (day(t) == (31 - x2)) && (hour(t) >= 2))
    DST = false;
  if (((month(t) == 10) && (day(t) > (31 - x2))) || (month(t) > 10) || (month(t) < 3))
    DST = false;
}

String parseGet (int startChar, int endChar, String getText) {
  uint8_t c;
  int i, count = 0;                             // int: uint8_t overflows with texts longer than 255 characters
  char tmpChar[] = { "0x00" };

  for (i = startChar; i < endChar; i++) {
    c = getText.charAt(i);
    switch (c) {
      case 0x2B: c = 0x20; break;               // convert '+' to space
      case 0x25:                                // %
        if (i <= endChar - 2) {                 // check text length
          if (getText.charAt(i + 1) == 0x25)    // skip if double %
            c = '\0';
          else                                  // get next 2 characters and convert the hex value to dec
            tmpChar[2] = getText.charAt(i + 1);          
            tmpChar[3] = getText.charAt(i + 2);
            tmpChar[4] = '\0';
            c = (int) strtol(tmpChar, 0, 16);
            i = i + 2;
        }
    }
    if (c != '\0')
      tmpBuffer[count++] = c;    
  }
  
  tmpBuffer[count] = '\0';
  return(tmpBuffer);
}

void playBuzzer() {
  #ifdef DEBUG
    Serial.println("Spiele Buzzer");
  #endif

  // core 3.x: ledcWriteTone() switches the resolution and sets its own duty cycle, so a later ledcWrite()
  // with an 8 bit value was far too quiet. Set frequency and resolution explicitly instead.
  const uint32_t buzzMaxDuty = (1UL << buzz_resolution) - 1;
  const uint32_t buzzDuty = buzzMaxDuty * buzz_volume / 100;          // buzz_volume in percent (50 = loudest for a passive buzzer)

  if (!ledcAttach(BUZZER_PIN, 600, buzz_resolution)) {
    #ifdef DEBUG
      Serial.println("Buzzer: ledcAttach fehlgeschlagen");
    #endif
    return;
  }
  for (int i = 600; i <= 1000; i += 200) {
    ledcChangeFrequency(BUZZER_PIN, i, buzz_resolution);
    ledcWrite(BUZZER_PIN, buzzDuty);
    delay(100);
  }
  ledcWrite(BUZZER_PIN, 0);
  ledcDetach(BUZZER_PIN);

  pinMode(BUZZER_PIN, INPUT);                     // make sure the buzzer is silent ;-)
}

//
// UTF8 conversion
//

uint8_t utf8Ascii(uint8_t ascii) {
  // Modified from original code at http://playground.arduino.cc/Main/Utf8ascii
  // Extended ASCII encoding should match the characters at http://www.ascii-code.com/  
  static uint8_t cPrev;
  uint8_t c = '\0';
  
  if (ascii < 0x7f || ascii == degCascii || ascii == degFascii) {
    cPrev = '\0';
    c = ascii;
  } else {
    switch (cPrev) {
      case 0xC2: c = ascii;  break;
      case 0xC3: c = ascii | 0xC0;  break;
      case 0x82: if (ascii==0xAC) c = 0x80;       // Euro symbol special case
    }
    cPrev = ascii;                                // save last char
  }
  return(c);
}

String utf8AsciiStr(char * s) {
  // Converting a UTF-8 string to Extended ASCII   
  uint8_t c;
  uint16_t k = 0;                                 // uint8_t would overflow at 256 characters and overwrite the beginning of the text
  
  while (*s != '\0' && k < BUF_SIZE - 1) {
    c = utf8Ascii(*s++);
    if (c != '\0')
      tmpBuffer[k++] = c;
  }
  tmpBuffer[k] = '\0';
  return(tmpBuffer);
}
