"""Background MQTT subscriber that relays sensor samples to SampleStore."""
import asyncio
import json
import logging
import os
from typing import Any

import paho.mqtt.client as mqtt

from app.schemas.sample import Sample
from app.services.sample_store import sample_store

logger = logging.getLogger(__name__)

MQTT_BROKER = os.getenv("MQTT_BROKER", "broker.hivemq.com")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_TOPIC = os.getenv("MQTT_TOPIC", "transient/rlc-01/samples")
MQTT_USERNAME = os.getenv("MQTT_USERNAME")
MQTT_PASSWORD = os.getenv("MQTT_PASSWORD")


class MQTTService:
    def __init__(self) -> None:
        self._client: mqtt.Client | None = None
        self._loop: asyncio.AbstractEventLoop | None = None

    def start(self, loop: asyncio.AbstractEventLoop) -> None:
        self._loop = loop
        client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
        if MQTT_USERNAME:
            client.username_pw_set(MQTT_USERNAME, MQTT_PASSWORD)

        client.on_connect = self._on_connect
        client.on_message = self._on_message
        client.on_disconnect = self._on_disconnect

        try:
            client.connect_async(MQTT_BROKER, MQTT_PORT, keepalive=60)
            client.loop_start()
            self._client = client
            logger.info("MQTT connecting to %s:%s (topic: %s)", MQTT_BROKER, MQTT_PORT, MQTT_TOPIC)
        except Exception as exc:
            logger.warning("Failed to start MQTT client: %s", exc)

    def stop(self) -> None:
        if self._client is not None:
            self._client.loop_stop()
            self._client.disconnect()
            self._client = None

    def _on_connect(
        self,
        client: mqtt.Client,
        userdata: Any,
        flags: mqtt.ConnectFlags,
        reason_code: mqtt.ReasonCode,
        properties: mqtt.Properties | None = None,
    ) -> None:
        if reason_code == 0:
            client.subscribe(MQTT_TOPIC)
            logger.info("MQTT connected and subscribed to %s", MQTT_TOPIC)
        else:
            logger.warning("MQTT connection failed with code %s", reason_code)

    def _on_disconnect(
        self,
        client: mqtt.Client,
        userdata: Any,
        disconnect_flags: mqtt.DisconnectFlags,
        reason_code: mqtt.ReasonCode,
        properties: mqtt.Properties | None = None,
    ) -> None:
        logger.info("MQTT disconnected (code: %s)", reason_code)

    def _on_message(self, client: mqtt.Client, userdata: Any, msg: mqtt.MQTTMessage) -> None:
        if self._loop is None:
            return
        try:
            payload = json.loads(msg.payload.decode("utf-8"))
            sample = Sample.model_validate(payload)
        except Exception as exc:
            logger.debug("Ignoring invalid MQTT payload on %s: %s", msg.topic, exc)
            return

        asyncio.run_coroutine_threadsafe(self._publish_sample(sample), self._loop)

    async def _publish_sample(self, sample: Sample) -> None:
        point = sample_store.add(sample)
        await sample_store.broadcast({"type": "sample", "data": point.model_dump(mode="json")})


mqtt_service = MQTTService()
