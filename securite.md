# Securisation de la Stack


## Docker Compose

### 1. Suppression des ports ouverts

Docker compose mets les services sur un réseau interne où ils se joignent par leur nom. `ports` sert uniquement à ouvrir un accés **depuis l'exterieur**.
Or, le docker compose ouvrait les ports de `influxdb` et  `mosquitto `, ce qui n'est pas recommendé, nous ne voulons pas qu'ils soient accessibles depuis l'exterieur. Seul grafana doit avoir un port d'ouvert, afin de consulter le dashboard.

Le port mosquitto étant ouvert + le paramètre `allow_anonymous` à `true`, **toute machine connecté sur le réseau peut accéder aux donnés publié sur mosquitto:**

<ajouter_photo>

Il faut également séparer les réseaux.

```yaml
 collector:
    networks: [ingest]
 ...

  grafana:
    image: grafana/grafana:13.0-slim
    ports:
      - 80:3000 # < On le garde
    networks: [storage]
 ...

  mosquitto:
    image: eclipse-mosquitto:latest
    ports:
      - 1883:1883 # On supprime
    networks: [ingest]
 ...

  telegraf:
    networks: [ingest,storage]
  ...

  influxdb:
    image: influxdb:3-core
    ports:
      - 8181:8181 # On supprime
    networks: [storage]
 ...
networks:
  ingest:
  storage:
```

Après modification, il n'est plus possible d'accéder aux informations de mosquitto vu que le port n'est plus ouvert:

<ajouter_photo>

### 2. Utiliser des versions fixes des images

Deux images utilisent des tags `latest`, il vaut mieux fixer la version de l'image afin d'être sûr que la stack n'utilise pas une nouvelle version qui contient une vulnérabilité.

Par conséquent, vu qu'on fixe la version de l'image, il faudra également faire des checks régulier si de nouvelles vulnérabilités ont été trouvées sur cette version.

changement de `eclipse-mosquitto:latest` vers `eclipse-mosquitto:2.1.4-alpine`, et`telegraf:latest` vers `telegraf:1.41`

## InfluxDB

InfluxDB est actuellement lancé sans authenticication

```yaml
 influxdb:
    image: influxdb:3-core
    ports:
      - 8181:8181
    command:
     ...
      - --without-auth
     ...
```

### Solution

Création d'un token admin qui sera utilisé pour les prochaines authentification

```sh
sr08@raspi:~/sr08 $ sudo docker compose exec influxdb influxdb3 create token --admin

New token created successfully!

Token: apiv3_xxxxxxx
HTTP Requests Header: Authorization: Bearer apiv3_xxxxxx

IMPORTANT: Store this token securely, as it will not be shown again.
```

#### 1. Ajout du token dans telegraph

Création d'un fichier .env:

```
INFLUX_TOKEN=apiv3_xxxx
```

Ajout dans le `docker-compose.yml`:

```yaml
 telegraf:
    image: telegraf:latest
    ...
    environment:
      - TELEGRAF_CONFIG_PATH=/telegraf/telegraf.conf
      - INFLUX_TOKEN=${INFLUX_TOKEN}
    ...
```

Ajout dans le `telegraph.conf`

```conf
[[outputs.influxdb_v3]]
  urls = ["http://influxdb:8181"]
  token = "${INFLUX_TOKEN}"
  database = "telegraf"

```

#### 2. Ajout du Bearer Token dans Grafana:

* Onglet Connection
* View Configured Data sources
* Influx DB
* Custom HTTP Headers
    * Header: Authorization
    * Value: Bearer api_v3xxxxxxx

## Mosquitto

Configuration de l'authentification au topic.

### Problème

Actuellement, aucune authentification est demandée, tout utilisateur peut écouter les données:

<mettre image>

De plus Collector est censé uniquement pouvoir publier et telegraf souscrire, ici, aucune vérification n'est faite. Un attaquant qui obient le user collector pourra s'en servir pour lire les données

### Solution 

Ajout de mot de passe + d'un ACL pour le contrôle d'authorisation

#### 1. Création des mots de passe

Création d'un mot de passe pour `collector` et `telegraf`, ajout dans l' `.env`:

```
MQTT_COLLECTOR_PASSWORD=XXXX
MQTT_TELEGRAF_PASSWORD=XXXX
```

#### 2. Les enregistre dans mosquitto

Mosquitto utilise un système de fichier avec le hash du password afin de le conserver [lien](https://mosquitto.org/documentation/authentication-methods/)

```
$ sudo docker run --rm -v "$PWD/mosquitto:/work" eclipse-mosquitto:latest mosquitto_passwd -b -c /work/passwd collector "$MQTT_COLLECTOR_PASSWORD"
$ sudo docker run --rm -v "$PWD/mosquitto:/work" eclipse-mosquitto:latest mosquitto_passwd -b /work/passwd telegraf "$MQTT_TELEGRAF_PASSWORD"
$ sudo chown 1883:1883 mosquitto/passwd
$ sudo chmod 600 mosquitto/passwd
```


#### 3. Création d'un fichier ACL

Création d'un fichier `mosquitto/acl`, [lien](https://mosquitto.org/documentation/plugins/acl-file/):

```
user collector
topic write sensors/#

user telegraf
topic read sensors/#
```
L'utilisateur collecteur peut uniquement publishe et telegraf peut uniquement lire.

#### 4. Ajout dans le Docker compose

On lit les volumes et les mots de passe dans le `docker-compose.yml`:

```yaml
  collector:
    build: .
    environment:
      - ...
      - MQTT_USER=collector
      - MQTT_PASSWORD=${MQTT_COLLECTOR_PASSWORD} # Ajout du mot de passe collector
  ...

  mosquitto:
    image: eclipse-mosquitto:latest
    volumes:
      - ...
      - ./mosquitto/passwd:/mosquitto/config/passwd:ro # Ajout du fichier passwd
      - ./mosquitto/acl:/mosquitto/config/acl:ro # Ajout du fichier acl
  ...

  telegraf:
    image: telegraf:latest
    volumes:
      - ./telegraf/telegraf.conf:/telegraf/telegraf.conf
    environment:
      - 
      - MQTT_PASSWORD=${MQTT_TELEGRAF_PASSWORD} # Ajout du mot de passe telegraf
    ...
```

#### 5. Modifier le fichier de config Mosquitto

Dans le fichier `mosquitto/mosquitto.conf`, mettre le `allow_anonymous` à `false`, et inclure le chemin du fichier passwd et acl.

```
allow_anonymous false

...
acl_file /mosquitto/config/acl
password_file /mosquitto/config/passwd
```

#### 6. Changer la méthode de connexion dans `collector.py`

Dans le fichier `collector.py` changer la méthode de connexion pour y ajouter un utilisateur et mot de passe:

```py
  mqttc = paho.Client() #ligne 123
  mqttc.username_pw_set(os.environ["MQTT_USER"], os.environ["MQTT_PASSWORD"])
  mqttc.connect(mqtt_host, mqtt_port)
```

#### 7. Changer la méthode de connexion pour telegraf

Dans `telegraf/telegraf.conf` ajouter le `username` et `passwd`:

```conf
[[inputs.mqtt_consumer]]
  servers = ["tcp://mosquitto:1883"]
  topics = ["sensors/#"]
  data_format = "influx"
  username = "telegraf"
  password = "${MQTT_PASSWORD}"
```

## Grafana

Sécurisation de Grafana

### Problème

Le mot de passe admin est toujours celui par défaut. Aucun compte `viewer`.

### Solution

Changement du mot de passe admin, création d'un rôle `viewer` et `editor` avec les permissions correspondantes.

Passage en Https via **Tailscale**:

Dans le `docker-compose.yml` dans le service `grafana` remplacer `80:3000` par `127.0.0.1:3000:3000`

puis

```
$ sudo tailscale serve --bg 3000
```

Grafana sera en HTTPS, mais **uniquement** via Tailscale. (pour l'instant je l'ai laissé comme avant)