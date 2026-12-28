FROM ghcr.io/astral-sh/uv:alpine3.23

WORKDIR /app

RUN uv python install 3.13

COPY requirements.txt ./
RUN uv venv && uv pip install -r requirements.txt && rm requirements.txt

COPY collector.py main.py

ENTRYPOINT [ "uv", "run", "main.py" ]
