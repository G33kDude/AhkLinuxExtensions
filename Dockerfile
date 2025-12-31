FROM debian:bookworm

# Get prerequisites for installing Wine
RUN apt update && apt install -y wget gpg

# Install Wine 
RUN dpkg --add-architecture i386 && \
    mkdir -pm755 /etc/apt/keyrings && \
    wget -O - https://dl.winehq.org/wine-builds/winehq.key | gpg --dearmor -o /etc/apt/keyrings/winehq-archive.key - && \
    wget -NP /etc/apt/sources.list.d/ https://dl.winehq.org/wine-builds/debian/dists/bookworm/winehq-bookworm.sources && \
    apt update && apt install -y libwine-dev

# Install dependencies
RUN apt install -y make libx11-dev libxtst-dev libxdo-dev libffi-dev