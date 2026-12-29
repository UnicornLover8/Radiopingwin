
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <string.h>

// ==============
// KONFIGURACJA
// ==============

// MAC DRUGIEJ PLYTKI
const uint8_t MAC_DRUGIEJ_PLYTKI[6] = {
  0x70, 0x4B, 0xCA, 0x17, 0x65, 0x6C
};

// Kanal Wi-Fi
const uint8_t KANAL = 1;

// Odstep miedzy wysylanymi pakietami
const uint32_t ODSTEP = 5;

// Czas ciszy, po ktorym jak odbiornik nic juz nie odbiera to wyswietla ile odebral
const uint32_t CZAS_CISZY = 2000;


// ==================
// ZMIENNE ODBIORNIKA
// ==================

// Liczba odebranych pakietow
uint32_t odebranePakiety = 0;

// Czas odebrania ostatniego pakietu
uint32_t ostatniPakiet = 0;

// Czy odebralismy cokolwiek?
bool trwaOdbior = false;


// ==================
// ZMIENNE NADAJNIKA
// ==================

// Czy aktualnie wysylamy pakiety?
bool nadaje = false;

// Ile pakietow pozostalo do wyslania?
uint32_t pozostalePakiety = 0;

// Czas ostatniej proby wyslania
uint32_t ostatniaWysylka = 0;

// Czy jest to pierwsza wysylka?
bool pierwszaWysylka = true;

// Czy poprzednia proba wysylania sie zakonczyla?
bool moznaNadac = true;


// ================
// BLOKADA DOSTEPU
// ================


// Blokada chroni zmienne uzywane przez oba miejsca
portMUX_TYPE blokada = portMUX_INITIALIZER_UNLOCKED;


// ===================
// ODBIERANIE PAKIETU
// ===================

void odbierzPakiet(const esp_now_recv_info_t *info,
                   const uint8_t *dane,
                   int dlugosc) {

  // Sprawdzamy, czy wiadomosc pochodzi od drugiej plytki
  if (info == nullptr || info->src_addr == nullptr) return;

  if (memcmp(info->src_addr, MAC_DRUGIEJ_PLYTKI, 6) != 0) return;

  // Kazdy wysylany przez nas pakiet ma rozmiar 1 bajta
  if (dlugosc != 1 || dane == nullptr) return;

  // Zwiekszamy licznik i zapisujemy czas odbioru
  // te blokady to po to ze w loopie mamy te same zmienne i zeby nie bylo zagrozenia ze 2 funkcje chca modyfikowac je naraz
  portENTER_CRITICAL(&blokada);

  odebranePakiety++;
  ostatniPakiet = millis();
  trwaOdbior = true;

  portEXIT_CRITICAL(&blokada);
}


// ==============================
// ZAKONCZENIE WYSYLANIA PAKIETU
// ==============================

void pakietWyslany(const esp_now_send_info_t *info,
                   esp_now_send_status_t status) {

  (void)info;
  (void)status;

  // Informujemy program, ze mozna wyslac kolejny pakiet
  portENTER_CRITICAL(&blokada);

  moznaNadac = true;

  portEXIT_CRITICAL(&blokada);
}


// ======================================
// SPRAWDZANIE, CZY ODBIOR DOBIEGL KONCA
// ======================================

void sprawdzOdbior() {

  uint32_t wynik = 0;
  bool pokazWynik = false;

  portENTER_CRITICAL(&blokada);

  // Czy odebralismy pakiety i minely 2 sekundy ciszy?
  if (trwaOdbior &&
      millis() - ostatniPakiet >= CZAS_CISZY) {

    wynik = odebranePakiety;

    // Przygotowujemy licznik na nastepna transmisje
    odebranePakiety = 0;
    trwaOdbior = false;

    pokazWynik = true;
  }

  portEXIT_CRITICAL(&blokada);

  // Wyswietlamy wynik poza sekcja krytyczna
  if (pokazWynik) {

    Serial.println();
    Serial.println("Wynik odbioru:");

    Serial.printf("Odebrano pakietow: %lu\n",
                  (unsigned long)wynik);
    Serial.println();
  }
}


// =====================
// ROZPOCZECIE WYSYLANIA
// =====================

void rozpocznijWysylanie(uint32_t liczba) {

  pozostalePakiety = liczba;

  nadaje = true;

  // Pierwszy pakiet wysylamy od razu
  pierwszaWysylka = true;

  Serial.println("Wysylanie.......");
}


// ===================
// NADAWANIE
// ===================

void wysylajPakiety() {

  bool gotowy;

  // Sprawdzamy, czy poprzedni pakiet zostal obsluzony
  portENTER_CRITICAL(&blokada);

  gotowy = moznaNadac;

  portEXIT_CRITICAL(&blokada);

  // Sprawdzamy, czy mozemy wyslac kolejny pakiet
  if (nadaje &&
      pozostalePakiety > 0 &&
      gotowy &&
      (pierwszaWysylka ||
       millis() - ostatniaWysylka >= ODSTEP)) {

    // Zajmujemy blokade do czasu callbacku
    portENTER_CRITICAL(&blokada);

    moznaNadac = false;

    portEXIT_CRITICAL(&blokada);

    // To jest zawartosc naszego pakietu
    uint8_t dane = 1;

    // Wysylamy jeden bajt do drugiej plytki
    esp_err_t wynik = esp_now_send(
      MAC_DRUGIEJ_PLYTKI,
      &dane,
      sizeof(dane)
    );

    ostatniaWysylka = millis();
    pierwszaWysylka = false;

    if (wynik == ESP_OK) {

      // Zmniejszamy liczbe pozostalych pakietow
      pozostalePakiety--;

    } else {

      // Jezeli zle to probujemy ponownie
      portENTER_CRITICAL(&blokada);

      moznaNadac = true;

      portEXIT_CRITICAL(&blokada);

      Serial.printf("Blad wysylania: %d\n", (int)wynik);
    }
  }

  // Sprawdzamy, czy wszystkie proby wysylania sie skonczyly
  portENTER_CRITICAL(&blokada);

  gotowy = moznaNadac;

  portEXIT_CRITICAL(&blokada);

  if (nadaje && pozostalePakiety == 0 && gotowy) {

    nadaje = false;

    Serial.println("WYSLANO WSZYSTKO!!!");
  }
}


// ======
// SETUP
// ======

void setup() {

  Serial.begin(115200);

  // Uruchamiamy Wi-Fi w trybie stacji
  WiFi.mode(WIFI_STA);

  // Ustawiamy kanal Wi-Fi
  esp_wifi_set_channel(KANAL, WIFI_SECOND_CHAN_NONE);

  // Uruchamiamy ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("Blad inicjalizacji ESP-NOW!");
    while (true) delay(1000);
  }

  // Rejestrujemy funkcje odbierania pakietow
  esp_now_register_recv_cb(odbierzPakiet);

  // Rejestrujemy funkcje informujaca o zakonczeniu wysylania
  esp_now_register_send_cb(pakietWyslany);

  // Dodajemy druga plytke do listy urzadzen
  esp_now_peer_info_t peerInfo = {};

  memcpy(peerInfo.peer_addr, MAC_DRUGIEJ_PLYTKI, 6);

  peerInfo.channel = KANAL;
  peerInfo.ifidx = WIFI_IF_STA;
  peerInfo.encrypt = false;

  if (esp_now_add_peer(&peerInfo) != ESP_OK) {
    Serial.println("Blad dodawania drugiej plytki!");
    while (true) delay(1000);
  }

  Serial.println("ESP-NOW gotowy!");
  Serial.println("Wpisz liczbe pakietow i nacisnij ENTER.");
}


// ================
// Petla programu
// ================

void loop() {

  // Odczytujemy liczbe wpisana w Serial Monitorze
  if (!nadaje && Serial.available()) {

    long liczba = Serial.parseInt();

    // Usuwamy pozostale znaki
    while (Serial.available()) {
      Serial.read();
    }
  if (liczba > 0) {
    rozpocznijWysylanie((uint32_t)liczba);
  } 
  else {
    Serial.println("Podaj liczbe wieksza od zera.");
  }
 }

  // Wykonujemy wysylanie
  wysylajPakiety();

  // Sprawdzamy, czy odbiornik powinien pokazac wynik
  sprawdzOdbior();
}
