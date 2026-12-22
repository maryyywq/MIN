FROM node:22-alpine AS build
WORKDIR /app
COPY package.json package-lock.json ./
RUN npm ci
COPY . .
# The browser talks to nginx only, which passes these paths on to the C server.
ENV VITE_WS_URL=wss://localhost:8443/ws VITE_API_URL=https://localhost:8443
RUN npm run build

FROM nginx:1.28-alpine
COPY nginx.conf /etc/nginx/conf.d/default.conf
COPY --from=build /app/dist /usr/share/nginx/html
