# Configuration de la Raspberry Pi et de la liaison radio XBee

## 1. Installation de Raspbian

### Préparation de la carte SD

Installer [Raspberry Pi Imager](https://www.raspberrypi.com/software/) sur la machine hôte :
```bash
sudo pacman -S rpi-imager
```

Pour autoriser l'écriture sur la carte SD :
```bash
sudo chmod -R o+rwX /dev/mmcblk0
```
> Remplacer `/dev/mmcblk0` si la carte SD est montée sur un autre périphérique. Vérifier le périphérique avec `lsblk` avant d'exécuter la commande.

### Configuration avec Raspberry Pi Imager

Lancer Raspberry Pi Imager et sélectionner les paramètres suivants :
- **Appareil :** Raspberry Pi 4
- **Système :** Other OS > Raspberry Pi OS Lite (64-bit)
- **Nom d'hôte :** `raspi`
- **Ville / fuseau horaire :** Paris
- **Nom d'utilisateur :** `sr08`
- **Mot de passe :** `#####`
- **Wi-Fi :** `pic`

Activer également SSH dans les options de personnalisation si nécessaire. Écrire ensuite l'image sur la carte SD, puis l'insérer dans la Raspberry et démarrer celle-ci.

### Première connexion

Vérifier que laRaspberry est accessible sur le réseau :
```bash
ping raspi.local
```

Se connecter en SSH :
```bash
ssh sr08@raspi
```

Mettre à jour le système :
```bash
sudo apt update && sudo apt upgrade -y && sudo apt autoremove -y
```

## 2. Connexion de la carte radio XBee

Brancher la carte radio sur un port USB du Raspberry Pi.

### Vérification de la connexion USB

Lister les périphériques USB :
```bash
lsusb
```

La carte doit apparaître avec une référence similaire à :
```bash
Future Technology Devices International, Ltd FT232 Serial (UART) IC
```
Le convertisseur FT232 assure la communication entre le port USB et l'interface série de la carte radio.

### Vérification du port série

Lister les ports série disponibles :
```bash
ls -l /dev/ttyUSB*
```

La carte apparaît normalement sous `/dev/ttyUSB0`.

### Gestion des permissions

Ajouter l'utilisateur courant au groupe `dialout`, qui autorise l'accès aux ports série :
```bash
sudo usermod -aG dialout $USER
```

La modification prend effet après une nouvelle session. Se déconnecter :
```bash
exit
```

Puis se reconnecter en SSH.

### Test avec Minicom

Installer Minicom :
```bash
sudo apt install minicom
```

Ouvrir une connexion série avec les paramètres suivants :
```bash
minicom -D /dev/ttyUSB0 -b 9600
```

Paramètres utilisés :
- **Port :** `/dev/ttyUSB0`
- **Débit :** 9600 bauds
- **Format :** 8 bits, sans parité, 1 bit de stop (8N1)
Pour quitter Minicom : `Ctrl+A`, puis `X`.

## 3. Installation de Visual Studio Code (facultatif)

Installer VS Code :
```bash
sudo apt-get install code
```
> Cette commande suppose que le dépôt fournissant le paquet `code` est déjà configuré sur Raspberry Pi OS.

## 4. Configuration de l'environnement Python

Nous utilisons uv pour gérer l'environnement virtuel et les dépendances Python.

### Installation de uv
```bash
curl -LsSf https://astral.sh/uv/install.sh | sh
```

### Création du projet

Créer un répertoire de travail :
```bash
mkdir sandbox
cd sandbox
```

Créer un environnement virtuel :
```bash
uv venv
```

Activer l'environnement :

bash

```
source .venv/bin/activate
```

Installer la bibliothèque `pyserial` pour communiquer avec le port série :
```bash
uv pip install pyserial
```

## 5. Test de communication avec Python

Créer un fichier `main.py` :

```bash
nano main.py
```

Y ajouter le code suivant :

```python

import serial
import time


# Configuration du port série
SERIAL_PORT = "/dev/ttyUSB0"
BAUDRATE = 9600
TIMEOUT = 2


def send_data(ser, message):
    """Envoie un message via le port série."""
    data = message.encode("utf-8") + b"\r\n"

    ser.write(data)
    ser.flush()

    print(f"[TX] {message}")


def receive_data(ser):
    """Lit les données disponibles sur le port série."""
    data = ser.read_until(b"\n")

    if data:
        message = data.decode("utf-8", errors="replace").strip()
        print(f"[RX] {message}")
        return message

    print("[RX] Aucune donnée reçue.")
    return None


def main():
    print(f"Connexion à {SERIAL_PORT} ({BAUDRATE} bauds)...")

    try:
        with serial.Serial(
            port=SERIAL_PORT,
            baudrate=BAUDRATE,
            bytesize=serial.EIGHTBITS,
            parity=serial.PARITY_NONE,
            stopbits=serial.STOPBITS_ONE,
            timeout=TIMEOUT,
            write_timeout=TIMEOUT,
            xonxoff=False,
            rtscts=False,
            dsrdtr=False
        ) as ser:

            print(f"[OK] Port série ouvert : {ser.name}")

            # Petit délai après l'ouverture du port
            time.sleep(0.2)

            # Envoi d'un message
            send_data(ser, "Hello XBee")

            # Lecture de la réponse
            receive_data(ser)

    except serial.SerialException as e:
        print(f"[ERREUR] Problème avec le port série : {e}")

    except serial.SerialTimeoutException:
        print("[ERREUR] Délai d'envoi dépassé.")

    except KeyboardInterrupt:
        print("\n[INFO] Interruption du programme.")

    finally:
        print("[INFO] Fin du programme.")


if __name__ == "__main__":
    main()
```

### Fonctionnement du test

Le programme ouvre le port série `/dev/ttyUSB0` avec une vitesse de 9600 bauds, puis envoie la chaîne `Hello XBee`.

Après une seconde, il lit les données disponibles sur le port série et les affiche dans le terminal.

En mode transparent, le XBee transmet par radio les données reçues sur son interface série : t'as capté, il en faut un deuxième pour communiquer

**Attention :** l'ouverture du port série confirme uniquement que la Rasp peut accéder à la carte radio. Elle ne confirme pas que la communication radio fonctionne. Pour obtenir une réponse, le second XBee doit être alimenté, configuré et connecté à un équipement capable de renvoyer les données.

### Exécution

Depuis le répertoire du projet :
```bash
uv run main.py
```

Si le second XBee renvoie les données reçues, le terminal affiche la réponse après l'envoi de `Hello XBee`.