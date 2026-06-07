FROM ubuntu:24.04

RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential \
        make \
        openmpi-bin \
        libopenmpi-dev \
        python3 \
        python3-matplotlib \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /project

COPY . .

RUN make

CMD ["bash", "docker-run.sh"]
