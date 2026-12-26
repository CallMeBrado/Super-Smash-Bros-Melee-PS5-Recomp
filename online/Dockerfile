FROM python:3.13-slim-bookworm
WORKDIR /app
ENV PYTHONUNBUFFERED=1 PYTHONDONTWRITEBYTECODE=1 ARENA_BIND=0.0.0.0 ARENA_PORT=8080
RUN python -m pip install --disable-pip-version-check --no-cache-dir aiohttp==3.14.1 && mkdir /data && chown 10001:10001 /data
COPY server.py .
USER 10001:10001
VOLUME ["/data"]
EXPOSE 8080
HEALTHCHECK --interval=12s --start-period=3s --timeout=4s --retries=3 CMD ["python","-c","import urllib.request; assert urllib.request.urlopen('http://127.0.0.1:8080/healthz', timeout=2).read()==b'ok\\n'"]
ENTRYPOINT ["python","-B","server.py"]
