# Image with nothing but passerelle and the certificate authorities. Run `sh build.sh` first: it fills dist/.
FROM alpine:3.25 AS files
COPY dist/passerelle /r/passerelle
RUN mkdir -p /r/c /r/work /r/tmp /r/etc/ssl/certs \
 && cp /etc/ssl/certs/ca-certificates.crt /r/etc/ssl/certs/ \
 && echo 'app:x:1000:1000::/work:/sbin/nologin' > /r/etc/passwd \
 && chown 1000:1000 /r/c /r/work && chmod 1777 /r/tmp

FROM scratch
LABEL org.opencontainers.image.source=https://github.com/levraiberet/passerelle \
      org.opencontainers.image.description="Runs Windows programs on Linux, without Wine" \
      org.opencontainers.image.licenses=GPL-3.0-only
COPY --from=files /r /
ENV PASSERELLE_C=/c
WORKDIR /work
USER 1000:1000
ENTRYPOINT ["/passerelle/passerelle"]
