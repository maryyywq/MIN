FROM debian:trixie-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
        gcc make libc6-dev libcrypt-dev libpq-dev libsodium-dev libssl-dev libwebsockets-dev \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY Makefile ./
COPY src ./src
RUN make

FROM debian:trixie-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
        libcrypt1 libpq5 libsodium23 libwebsockets19t64 \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --system --home-dir /app app \
    && mkdir -p /app/uploads && chown -R app /app
COPY --from=build /src/server /usr/local/bin/min-server
USER app
WORKDIR /app
CMD ["min-server", "config.conf"]
