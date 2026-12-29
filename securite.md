# Securisation de la Stack


## Docker Compose

### Suppression des ports ouverts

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