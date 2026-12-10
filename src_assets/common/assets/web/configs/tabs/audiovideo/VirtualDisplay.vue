<script setup>
import { ref } from 'vue'
import Checkbox from '../../../Checkbox.vue'
import PlatformLayout from '../../../PlatformLayout.vue'

const props = defineProps({
  platform: String,
  config: Object,
})

const config = ref(props.config)
</script>

<template>
  <PlatformLayout :platform="platform">
    <template #windows>
      <div class="mb-3">
        <Checkbox
          id="virtual_display"
          locale-prefix="config"
          v-model="config.virtual_display"
          default="false"
        />

        <div v-if="config.virtual_display" class="mt-2 ps-4">
          <label for="virtual_display_device" class="form-label">
            {{ $t('config.virtual_display_device') }}
          </label>
          <input
            type="text"
            class="form-control"
            id="virtual_display_device"
            placeholder="{de9bb7e2-186e-505b-9e93-f48793333810}"
            v-model="config.virtual_display_device"
          />
          <div class="form-text">{{ $t('config.virtual_display_device_desc') }}</div>
        </div>
      </div>

      <div class="alert alert-info" v-if="config.virtual_display">
        {{ $t('config.virtual_display_requires_driver') }}
        <a href="https://github.com/VirtualDrivers/Virtual-Display-Driver" target="_blank" rel="noopener">
          Virtual Display Driver
        </a>
        <div class="mt-2">
          <code>winget install VirtualDrivers.Virtual-Display-Driver</code>
        </div>
      </div>
    </template>
  </PlatformLayout>
</template>
