# Relier le NXP Rapid IoT au Raspberry Pi (projet SR08)

**Statut : guide à valider.** Ce que le Rapid IoT permet est confirmé par les fiches NXP. Les étapes de programmation et le script Python n'ont pas été testés (nous n'avons pas eu le kit ni le Raspberry pendant cette séance).

## 1. Ce qu'est le Rapid IoT
Le kit NXP Rapid IoT (SLN-RPK-NODE) contient :
- un microcontrôleur principal **Kinetis K64F** (Cortex-M4) ;
- un microcontrôleur radio **KW41Z** : **Bluetooth Low Energy, Thread et Zigbee** ;
- des capteurs intégrés (température/humidité, qualité de l'air, lumière, etc.) et un tag NFC ;
- une programmation par l'IDE web **Atmosphere** (blocs graphiques) ou par MCUXpresso (C).

Le Rapid IoT n'a pas de port XBee et ne parle pas 802.15.4 « XBee » directement. Il faut donc choisir une liaison commune avec le Raspberry.

## 2. Choix de liaison recommandé : Bluetooth Low Energy (BLE)
Le Raspberry Pi 4 a le Bluetooth intégré. Le Rapid IoT joue le rôle de **périphérique BLE** (il publie ses mesures), le Raspberry le rôle de **central** (il se connecte et lit).

```
Rapid IoT (capteurs internes)  --BLE-->  Raspberry Pi 4  --> CSV   (même fichier que les mesures XBee)
ESP32 + XBee  ~~ radio 802.15.4 ~~  XBee récepteur --USB--> Raspberry Pi 4
```

Autres options (plus lourdes) : Thread (nécessite un routeur de bordure « border router » sur le Raspberry) ; passerelle via smartphone.

## 3. Étapes
1. **Mettre à jour / tester le Rapid IoT** : l'allumer, vérifier qu'il démarre et que l'application d'origine (station météo) fonctionne.
2. **Programmer un service BLE** : dans l'IDE Atmosphere, créer une application qui lit les capteurs (température, humidité, qualité de l'air) et les expose en **BLE (GATT)** : un service avec une caractéristique par mesure, en mode « lecture / notification ».
3. **Noter l'adresse Bluetooth** du Rapid IoT et les **UUID** du service et des caractéristiques.
4. **Préparer le Raspberry** :
   ```bash
   sudo apt update
   sudo apt install bluetooth bluez python3-pip
   pip3 install bleak
   bluetoothctl            # puis : scan on  -> repérer l'adresse du Rapid IoT
   ```
5. **Lire les mesures en Python** (squelette à adapter avec vos UUID) :
   ```python
   import asyncio, csv
   from datetime import datetime
   from bleak import BleakClient

   ADRESSE = "AA:BB:CC:DD:EE:FF"                  # adresse du Rapid IoT
   UUID_TEMPERATURE = "00000000-0000-0000-0000-000000000000"   # à remplacer

   async def main():
       async with BleakClient(ADRESSE) as client:
           octets = await client.read_gatt_char(UUID_TEMPERATURE)
           print(datetime.now().isoformat(timespec="seconds"), octets)

   asyncio.run(main())
   ```
6. **Enregistrer** dans un CSV à part (`mesures_rapid_iot.csv`) avec la date et l'heure, comme pour le récepteur XBee.
7. **Tester** : comparer la température du Rapid IoT avec celle du DHT11 de l'ESP32 pour vérifier la cohérence.

## 4. Rôle dans le projet
Le Rapid IoT peut servir de **second nœud de mesure** (autre emplacement de la zone, mesures ambiantes) ou de **comparaison** avec le nœud ESP32 + XBee. Le rôle exact est à valider avec l'encadrant.

## Sources
- NXP / DigiKey : Rapid IoT Prototyping Kit (KW41Z : BLE, Thread, Zigbee ; Atmosphere web IDE) : https://www.digikey.com/en/product-highlight/n/nxp-semi/rapid-iot-prototyping-kit
- Fiche technique SLN-RPK-NODE : https://www.farnell.com/datasheets/2580853.pdf
