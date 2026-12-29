# devkitPro with ounce-devkit (https://github.com/ouncebrew/ounce-devkit), for builds that run on a Switch 2
FROM docker.io/devkitpro/devkita64:20260219
ARG OUNCE_DEVKIT=5e957599b
RUN git clone -q https://github.com/ouncebrew/ounce-devkit /tmp/ounce && git -C /tmp/ounce checkout -q $OUNCE_DEVKIT && sh /tmp/ounce/install.sh \
 && rm -rf /tmp/ounce && dkp-pacman -Q libounce ouncevk libkaihen | tee /opt/devkitpro/ounce-versions.txt
