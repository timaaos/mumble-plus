FROM ubuntu:24.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends ca-certificates libssl3t64 \
    && rm -rf /var/lib/apt/lists/*
COPY lib /opt/mumble/lib
COPY plugins /opt/mumble/plugins
ENV LANG=C.UTF-8
ENV LD_LIBRARY_PATH=/opt/mumble/lib QT_PLUGIN_PATH=/opt/mumble/plugins
COPY mumble-server /usr/local/bin/mumble-server
RUN install -d -o ubuntu -g ubuntu /data && touch /data/.mumbleplus
USER ubuntu
WORKDIR /data
EXPOSE 64738/tcp 64738/udp
ENV MUMBLE_CUSTOM_CONFIG_FILE=/config/murmur.ini
ENTRYPOINT ["/bin/sh", "-c", "exec mumble-server --foreground --ini \"$MUMBLE_CUSTOM_CONFIG_FILE\" \"$@\"", "mumble-server"]
