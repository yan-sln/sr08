#!/usr/bin/env python3
"""
SR08 - Raspberry Pi : reception des mesures envoyees par l'ESP32 via les modules XBee.

Montage : ESP32 -> XBee emetteur ~~ radio ~~ XBee recepteur -> (cable USB) -> Raspberry Pi
Le XBee recepteur doit etre en mode transparent (AP=0), 9600 bauds, ID=1234, MY=2, DL=1.

Ligne recue (toutes les 10 s) :
    T=24.0;H=34.0;LPO=0.00;POUSSIERE=0.6;GAZ=145;PIR=0

Ce script :
  - trouve tout seul le port USB du XBee (/dev/ttyUSB0, /dev/ttyACM0 ...) ou utilise celui donne en argument ;
  - se reconnecte automatiquement si le cable USB est debranche ou si le XBee redemarre ;
  - verifie chaque ligne (ignore le bruit radio, les lignes coupees) ;
  - enregistre les mesures valides dans un fichier CSV (une ligne par mesure, avec la date et l'heure) ;
  - ecrit aussi la derniere mesure dans derniere_mesure.json (pratique pour une page web ou un autre programme).

Installation (une seule fois) :
    sudo apt install python3-pip        (si necessaire)
    pip3 install pyserial
    sudo usermod -a -G dialout $USER    (puis se deconnecter / reconnecter : droit d'acceder au port USB)

Utilisation :
    python3 recepteur_raspberry_xbee.py                  # port detecte automatiquement
    python3 recepteur_raspberry_xbee.py /dev/ttyUSB0     # port impose
    python3 recepteur_raspberry_xbee.py --csv mes_mesures.csv
Arret : Ctrl+C.
"""
import argparse
import csv
import glob
import json
import math
import os
import sys
import time
from datetime import datetime

import paho.mqtt.client as paho
import serial  # pip3 install pyserial

VITESSE = 9600                      # identique a BD=3 (9600) des XBee et a l'ESP32
CHAMPS = ["T", "H", "LPO", "POUSSIERE", "GAZ", "PIR"]
ENTETE = ["horodatage", "temperature_C", "humidite_pct", "lpo_pct",
          "poussiere_pcs_par_0.01cf", "gaz_adc_0_4095", "pir"]
# Bornes de bon sens : une valeur hors de ces plages vient d'un bruit radio, pas d'un capteur
BORNES = {"T": (-40, 85), "H": (0, 100), "LPO": (0, 100),
          "POUSSIERE": (0, 100000), "GAZ": (0, 4095), "PIR": (0, 1)}


def analyser_ligne(texte):
    """Transforme 'T=24.0;H=34.0;...' en dictionnaire de nombres.
    Une valeur 'nan' (capteur DHT11 en erreur) devient None.
    Leve ValueError si la ligne est invalide."""
    valeurs = {}
    for morceau in texte.strip().split(";"):
        cle, sep, val = morceau.partition("=")
        if not sep:
            raise ValueError("morceau sans '=' : %r" % morceau)
        valeurs[cle.strip()] = val.strip()
    resultat = {}
    for c in CHAMPS:
        if c not in valeurs:
            raise ValueError("champ manquant : " + c)
        nombre = float(valeurs[c])
        if math.isnan(nombre):
            resultat[c] = None
            continue
        bas, haut = BORNES[c]
        if not (bas <= nombre <= haut):
            raise ValueError("%s hors limites : %s" % (c, nombre))
        resultat[c] = nombre
    return resultat


def trouver_port():
    """Premier port serie USB trouve (XBee en USB = ttyUSB* ou ttyACM*), sinon None."""
    candidats = sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*"))
    return candidats[0] if candidats else None


def ouvrir(port_impose):
    """Boucle jusqu'a obtenir un port ouvert (attend si le cable est debranche)."""
    while True:
        port = port_impose or trouver_port()
        if port:
            try:
                flux = serial.Serial(port, VITESSE, timeout=2)
                print("[%s] Port %s ouvert a %d bauds." % (maintenant(), port, VITESSE))
                return flux
            except (serial.SerialException, OSError) as e:
                print("[%s] Impossible d'ouvrir %s : %s" % (maintenant(), port, e))
        else:
            print("[%s] Aucun port USB trouve (XBee branche ?). Nouvel essai dans 5 s..." % maintenant())
        time.sleep(5)


def maintenant():
    return datetime.now().strftime("%H:%M:%S")


def ecrire_json(chemin, horodatage, mesure):
    temporaire = chemin + ".tmp"            # ecriture complete puis remplacement : fichier jamais a moitie ecrit
    with open(temporaire, "w", encoding="utf-8") as f:
        json.dump({"horodatage": horodatage, **mesure}, f)
    os.replace(temporaire, chemin)


def main():
    p = argparse.ArgumentParser(description="Reception XBee -> CSV (projet SR08)")
    p.add_argument("port", nargs="?", help="port serie (ex : /dev/ttyUSB0). Par defaut : detection automatique")
    p.add_argument("--csv", default="mesures_capteurs.csv", help="fichier CSV de sortie")
    p.add_argument("--json", default="derniere_mesure.json", help="fichier JSON de la derniere mesure")
    args = p.parse_args()

    mqtt_host = os.getenv("MQTT_HOST")
    mqtt_port = int(os.environ.setdefault("MQTT_PORT", "1883"))
    mqtt_topic = os.getenv("MQTT_TOPIC")

    if mqtt_host is None or mqtt_topic is None:
        raise ValueError("Les variables environnement 'MQTT_HOST' et 'MQTT_TOPIC' doivent être définies")

    mqttc = paho.Client()
    mqttc.username_pw_set(os.environ["MQTT_USER"], os.environ["MQTT_PASSWORD"])
    mqttc.connect(mqtt_host, mqtt_port)

    nouveau = not os.path.exists(args.csv) or os.path.getsize(args.csv) == 0
    with open(args.csv, "a", newline="", encoding="utf-8") as f:
        ecrivain = csv.writer(f)
        if nouveau:
            ecrivain.writerow(ENTETE)
            f.flush()
        flux = ouvrir(args.port)
        recues = ignorees = 0
        print(f"Ecoute... (Ctrl+C pour arreter). Fichier : {args.csv}")
        try:
            while True:
                try:
                    brut = flux.readline().decode("utf-8", errors="ignore").strip()
                except (serial.SerialException, OSError):
                    print(f"[{maintenant()}] Liaison USB perdue. Reconnexion...")
                    try:
                        flux.close()
                    except Exception:
                        pass
                    flux = ouvrir(args.port)
                    continue
                if not brut:
                    continue                # delai depasse sans donnees : on continue d'attendre
                try:
                    print("brut recu")
                    mesure = analyser_ligne(brut)
                except ValueError as e:
                    ignorees += 1
                    print(f"[{maintenant()}] Ligne ignoree ({e}) : {brut!r}")
                    continue
                horodatage = datetime.now().isoformat(timespec="seconds")
                ligne = [horodatage] + ["" if mesure[c] is None else mesure[c] for c in CHAMPS]

                mqtt_payload = "environment " + ",".join([f"{key}={value}" for key, value in mesure.items()])
                res = mqttc.publish(mqtt_topic, mqtt_payload)
                if res.rc != paho.MQTT_ERR_SUCCESS:
                    print(f"[{maintenant()}] Erreur lors de la publication MQTT : {res.rc}")
                ecrivain.writerow(ligne)
                f.flush()                   # ecrit sur la carte SD tout de suite (coupure de courant)
                ecrire_json(args.json, horodatage, mesure)
                recues += 1
                print("[%s] #%d  T=%s  H=%s  poussiere=%s  gaz=%s  pir=%s" % (
                    maintenant(), recues, mesure["T"], mesure["H"], mesure["POUSSIERE"], mesure["GAZ"], mesure["PIR"]))
        except KeyboardInterrupt:
            print("\nArret. %d mesures enregistrees, %d lignes ignorees." % (recues, ignorees))
        finally:
            flux.close()


if __name__ == "__main__":
    sys.exit(main())
