// SR08 - ESP32 : lit 4 capteurs et envoie les mesures par radio (XBee) toutes les 10 s.
//
// Branchements (voir le schema de cablage) :
//   DHT11  DATA -> GPIO14 (alim 3,3 V)          [ne PAS utiliser GPIO12 : broche de demarrage, bloque le televersement]
//   PPD42NS P1 -> resistance 3,3 kOhm -> GPIO27 (alim 5 V sur VIN)
//   MQ2    AO   -> GPIO4 (direct ; alimenter le MQ2 en 3,3 V pour ne pas saturer a 4095)
//   PIR    OUT  -> GPIO18
//   XBee   DOUT (pin 2) -> GPIO26 (RX2) | DIN (pin 3) <- GPIO25 (TX2) | VCC (pin 1) -> 3V3 | GND (pin 10) -> GND
//
// Aucune bibliotheque a installer : le DHT11 est lu directement par le programme.
// Carte Arduino IDE : "ESP32 Dev Module". Moniteur serie : 115200 bauds.
// XBee de l'ESP32 (regle avec XCTU) : ID=1234, MY=1, DL=2, AP=0, BD=9600.
// XBee recepteur (cable USB vers le Raspberry) : ID=1234, MY=2, DL=1, AP=0, BD=9600.
//
// Ligne envoyee (texte) : T=24.0;H=34.0;LPO=0.00;POUSSIERE=0.6;GAZ=145;PIR=0
#define DHT_PIN   14
#define DUST_PIN  27
#define GAZ_PIN    4
#define PIR_PIN   18
#define XB_RX     26
#define XB_TX     25

// L'XBee est deja regle avec XCTU : mettre 1 pour que l'ESP32 le reconfigure au demarrage
#define CONFIGURER_XBEE 0

// Seuils de bon fonctionnement
#define GAZ_MIN 20        // en dessous : capteur gaz non alimente ou fil debranche
#define GAZ_MAX 4090      // au dessus : capteur sature
#define DELAI_POUSSIERE_MS 120000UL   // ERREUR si aucune impulsion de poussiere depuis 2 min

unsigned long derniereImpulsion = 0;

// Reglages voulus pour le XBee branche sur l'ESP32 (valeurs hexadecimales, comme dans XCTU)
#define XB_ID  0x1234
#define XB_MY  1
#define XB_DL  2

HardwareSerial XB(2);

String lire(unsigned long ms) {
  String s;
  unsigned long t = millis();
  while (millis() - t < ms) {
    while (XB.available()) s += (char)XB.read();
  }
  return s;
}

String at(const char* cmd) {               // envoie une commande AT, renvoie la reponse
  XB.print(cmd);
  XB.print("\r");
  String r = lire(400);
  r.trim();
  return r;
}

long val(const String& s) { return strtol(s.c_str(), NULL, 16); }

bool entrerModeCommande() {                // 1 s de silence, +++, 1 s de silence
  delay(1200);
  XB.print("+++");
  delay(1200);
  String r = lire(1500);
  return r.indexOf("OK") >= 0;
}

void configurerXBee() {
  Serial.println("XBee : verification de la configuration...");
  while (XB.available()) XB.read();

  if (!entrerModeCommande()) {
    // le module est peut-etre en mode API (AP=1) : on envoie une trame API "AP=0", puis on reessaie
    const uint8_t apZero[] = {0x7E, 0x00, 0x05, 0x08, 0x01, 0x41, 0x50, 0x00, 0x65};
    XB.write(apZero, sizeof(apZero));
    delay(1000);
    lire(500);
    if (!entrerModeCommande()) {
      Serial.println("XBee : pas de mode commande (verifier DOUT->26, DIN<-25, 3V3, GND). On continue sans configurer.");
      return;
    }
  }

  bool ok = (val(at("ATID")) == XB_ID) && (val(at("ATMY")) == XB_MY) && (val(at("ATDL")) == XB_DL)
         && (val(at("ATAP")) == 0) && (val(at("ATIR")) == 0)
         && (val(at("ATD0")) == 0) && (val(at("ATD4")) == 0);

  if (ok) {
    Serial.println("XBee : configuration deja bonne.");
  } else {
    Serial.println("XBee : ecriture de la configuration...");
    at("ATID 1234");
    at("ATMY 1");
    at("ATDL 2");
    at("ATAP 0");                          // mode transparent
    at("ATIR 0");                          // pas d'envoi automatique d'entrees
    at("ATD0 0");
    at("ATD4 0");
    Serial.print("ATWR -> "); Serial.println(at("ATWR"));
  }
  at("ATCN");                              // quitte le mode commande
}

// retourne 0 = OK ; 1 = pas de reponse du capteur ; 2/3 = reponse incomplete ; 4 = erreur de checksum
int lireDHT11(float &t, float &h, uint8_t *raw) {
  uint8_t d[5] = {0, 0, 0, 0, 0};
  pinMode(DHT_PIN, OUTPUT);
  digitalWrite(DHT_PIN, LOW);  delay(20);           // demande de mesure (>18 ms)
  digitalWrite(DHT_PIN, HIGH); delayMicroseconds(40);
  pinMode(DHT_PIN, INPUT_PULLUP);
  noInterrupts();
  uint32_t t0 = micros();
  while (digitalRead(DHT_PIN) == HIGH) if (micros() - t0 > 200) { interrupts(); return 1; }
  t0 = micros();
  while (digitalRead(DHT_PIN) == LOW)  if (micros() - t0 > 200) { interrupts(); return 2; }
  t0 = micros();
  while (digitalRead(DHT_PIN) == HIGH) if (micros() - t0 > 200) { interrupts(); return 3; }
  for (int i = 0; i < 40; i++) {
    t0 = micros();
    while (digitalRead(DHT_PIN) == LOW)  if (micros() - t0 > 150) { interrupts(); return 2; }
    t0 = micros();
    while (digitalRead(DHT_PIN) == HIGH) if (micros() - t0 > 150) { interrupts(); return 3; }
    uint32_t dur = micros() - t0;
    d[i / 8] <<= 1;
    if (dur > 40) d[i / 8] |= 1;                    // niveau haut long = bit 1
  }
  interrupts();
  for (int i = 0; i < 5; i++) raw[i] = d[i];
  if ((uint8_t)(d[0] + d[1] + d[2] + d[3]) != d[4]) return 4;
  h = d[0] + d[1] / 10.0;
  t = d[2] + d[3] / 10.0;
  return 0;
}

void setup() {
  Serial.begin(115200);
  XB.begin(9600, SERIAL_8N1, XB_RX, XB_TX);
  pinMode(DUST_PIN, INPUT_PULLUP);
  pinMode(PIR_PIN, INPUT);
  analogSetPinAttenuation(GAZ_PIN, ADC_11db);
  delay(2500);                              // laisse le DHT11 se stabiliser apres la mise sous tension
#if CONFIGURER_XBEE
  configurerXBee();
#endif
  Serial.println("Mesure + envoi toutes les 10 s (poussiere : environ 1 min de chauffe)");
}

void loop() {
  unsigned long bas = 0, debut = millis();
  int impulsions = 0, pir = 0, n = 0;
  long sommeGaz = 0;

  while (millis() - debut < 10000) {        // fenetre de 10 s : poussiere + PIR + gaz
    unsigned long d = pulseIn(DUST_PIN, LOW, 100000);
    if (d > 0) impulsions++;
    bas += d;
    if (digitalRead(PIR_PIN)) pir = 1;
    sommeGaz += analogRead(GAZ_PIN);
    n++;
  }

  float ratio = bas / 10000000.0 * 100.0;
  float conc  = 1.1 * pow(ratio, 3) - 3.8 * pow(ratio, 2) + 520 * ratio + 0.62;
  int gaz = sommeGaz / n;
  float t = NAN, h = NAN;                   // DHT11 : lecture directe (sans bibliotheque), 3 essais
  int errDht = 0;
  for (int i = 0; i < 3 && (isnan(t) || isnan(h)); i++) {
    uint8_t raw[5];
    float tt, hh;
    errDht = lireDHT11(tt, hh, raw);
    if (errDht == 0) { t = tt; h = hh; }
    else delay(2000);
  }
  if (errDht) Serial.printf("   DHT11 erreur %d (1=pas de reponse, 2/3=incomplet, 4=checksum)\n", errDht);

  // Etat de fonctionnement des capteurs
  if (impulsions > 0) derniereImpulsion = millis();
  bool dhtOk = !isnan(t) && !isnan(h);
  bool gazOk = (gaz >= GAZ_MIN) && (gaz <= GAZ_MAX);
  bool poussiereOk = (derniereImpulsion != 0) && (millis() - derniereImpulsion < DELAI_POUSSIERE_MS);
  bool toutOk = dhtOk && gazOk && poussiereOk;

  char ligne[140];
  snprintf(ligne, sizeof(ligne), "T=%.1f;H=%.1f;LPO=%.2f;POUSSIERE=%.1f;GAZ=%d;PIR=%d",
           t, h, ratio, conc, gaz, pir);

  Serial.println(ligne);                    // affichage dans le Moniteur serie
  Serial.print("   impulsions poussiere = "); Serial.println(impulsions);
  XB.println(ligne);                        // envoi par radio via le XBee
  Serial.println("   -> envoye au XBee");
  Serial.printf("   DHT11=%s  GAZ=%s  POUSSIERE=%s  -> %s\n",
                dhtOk ? "OK" : "ERREUR", gazOk ? "OK" : "ERREUR", poussiereOk ? "OK" : "ERREUR",
                toutOk ? "TOUT FONCTIONNE" : "DEFAUT");

  while (XB.available()) {                  // affiche ce que l'XBee renvoie
    Serial.write(XB.read());
  }
}
