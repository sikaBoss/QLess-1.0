
FROM debian:bookworm-slim

RUN apt-get update && apt-get install -y \
    g++ \
    make \
    pkg-config \
    libcurl4-openssl-dev \
    libssl-dev \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY . .

RUN g++ -std=c++17 \
    main.cpp \
    firebase.cpp \
    firebase_auth.cpp \
    firestore.cpp \
    scheduler.cpp \
    scheduler_runner.cpp \
    ticket.cpp \
    ticket_number.cpp \
    otp.cpp \
    -o qless \
    $(pkg-config --cflags --libs libcurl openssl) \
    -pthread

CMD ["./qless"]
