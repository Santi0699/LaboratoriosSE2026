################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (13.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Statechart/src-gen/Statechart.c 

OBJS += \
./Statechart/src-gen/Statechart.o 

C_DEPS += \
./Statechart/src-gen/Statechart.d 


# Each subdirectory must supply rules for building sources it contributes
Statechart/src-gen/%.o Statechart/src-gen/%.su Statechart/src-gen/%.cyclo: ../Statechart/src-gen/%.c Statechart/src-gen/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m4 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F407xx -c -I../Core/Inc -I"D:/wks/LAB_6_V2/Statechart/src-gen" -I"D:/wks/LAB_6_V2/Statechart/src" -I../Drivers/STM32F4xx_HAL_Driver/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc/Legacy -I../Drivers/CMSIS/Device/ST/STM32F4xx/Include -I../Drivers/CMSIS/Include -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Statechart-2f-src-2d-gen

clean-Statechart-2f-src-2d-gen:
	-$(RM) ./Statechart/src-gen/Statechart.cyclo ./Statechart/src-gen/Statechart.d ./Statechart/src-gen/Statechart.o ./Statechart/src-gen/Statechart.su

.PHONY: clean-Statechart-2f-src-2d-gen

