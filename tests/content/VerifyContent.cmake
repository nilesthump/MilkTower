cmake_minimum_required(VERSION 3.24)

if(NOT PROGRAM OR NOT CARDS OR NOT WORK)
    message(FATAL_ERROR "需指定 PROGRAM、CARDS 和 WORK")
endif()

# 每次使用独立目录。即使并行运行，也不覆盖真实卡包或其他测试的数据。
string(RANDOM LENGTH 16 run_id)
set(catalog "${WORK}/cards-${run_id}")
file(MAKE_DIRECTORY "${catalog}")
file(SHA256 "${PROGRAM}" original_hash)

function(run_cards)
    execute_process(
        COMMAND "${PROGRAM}" --catalog "${catalog}" ${ARGV}
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error
        ENCODING UTF-8 TIMEOUT 5
    )
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "${ARGV} 执行失败 (${result})\n${output}\n${error}")
    endif()
    set(trace "${output}" PARENT_SCOPE)
endfunction()

function(check_count expected)
    run_cards(--list)
    if(NOT trace MATCHES "^cards=${expected}(\n|$)")
        message(FATAL_ERROR "预期 ${expected} 张卡，实际输出\n${trace}")
    endif()
endfunction()

function(check_card id before after)
    run_cards(--try "${id}")
    string(FIND "\n${trace}\n" "\nbefore-resolution ${before}\n" start)
    string(FIND "\n${trace}\n" "\nafter-resolution ${after}\n" finish)
    if(start LESS 0 OR finish LESS_EQUAL start)
        message(FATAL_ERROR "卡牌 ${id} 预期从 ${before} 变为 ${after}，实际输出\n${trace}")
    endif()
    message(STATUS "卡牌 ${id}\n${trace}")
endfunction()

file(COPY "${CARDS}/base.json" DESTINATION "${catalog}")
check_count(3)
execute_process(
    COMMAND "${PROGRAM}" --catalog "${catalog}" --try 101
    RESULT_VARIABLE missing ERROR_VARIABLE diagnostic ENCODING UTF-8 TIMEOUT 5
)
if(NOT missing STREQUAL "1" OR NOT diagnostic MATCHES "Unknown card 101([^0-9]|$)")
    message(FATAL_ERROR "缺少混合卡包时试用 101 应正常拒绝，实际返回 ${missing}\n${diagnostic}")
endif()

file(COPY "${CARDS}/mixed.json" DESTINATION "${catalog}")
check_count(6)
check_card(101 "hp=8 energy=2 hand=2 shields=0 ally=1 enemies=10,20"
               "hp=21 energy=4 hand=2 shields=0 ally=1 enemies=0,20")
check_card(102 "hp=8 energy=2 hand=0 shields=1 ally=1 enemies=10,20"
               "hp=8 energy=3 hand=0 shields=1 ally=2 enemies=6,18")
check_card(103 "hp=8 energy=2 hand=1 shields=0 ally=1 enemies=10,20"
               "hp=14 energy=3 hand=1 shields=0 ally=1 enemies=0,20")

# 从实际手牌依次出三张混合牌。出牌后右侧卡牌向左补位。
function(check_play inputs outcome)
    file(WRITE "${catalog}/input.txt" "${inputs}")
    execute_process(
        COMMAND "${PROGRAM}" --catalog "${catalog}" --play
        INPUT_FILE "${catalog}/input.txt"
        RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error
        ENCODING UTF-8 TIMEOUT 5
    )
    if(NOT result STREQUAL "0" OR NOT output MATCHES "${outcome}")
        message(FATAL_ERROR "试玩未到达预期终局\n${output}\n${error}")
    endif()
    foreach(name IN LISTS ARGN)
        if(NOT output MATCHES "打出「${name}」")
            message(FATAL_ERROR "未能从手牌打出 ${name}\n${output}")
        endif()
    endforeach()
endfunction()

check_play("end\nundo\n4 1\n4\n4\n2\n" "战斗胜利" "汲泉" "回潮" "飞针")
check_play("end\nconfirm\nend\nconfirm\nend\nconfirm\n" "战斗失败")

# 这张牌只在编译完成后写入测试目录。修改同一张牌的伤害应直接影响结算。
foreach(damage IN ITEMS 4 7)
    string(CONFIGURE [=[
        {"schemaVersion": 1, "cards": [
          {"id": 909, "name": "Probe", "cost": 1, "steps": [
            {"type": "shield", "count": 2},
            {"type": "attack", "amount": @damage@}
          ]}
        ]}
    ]=] probe @ONLY)
    file(WRITE "${catalog}/probe.json" "${probe}")
    check_count(7)
    math(EXPR remaining "10 - ${damage}")
    check_card(909 "hp=8 energy=2 hand=0 shields=2 ally=1 enemies=10,20"
                   "hp=8 energy=2 hand=0 shields=2 ally=1 enemies=${remaining},20")
endforeach()

file(SHA256 "${PROGRAM}" final_hash)
if(NOT original_hash STREQUAL final_hash)
    message(FATAL_ERROR "验证期间可执行文件发生了变化")
endif()
message(STATUS "同一可执行文件完成全部验证，SHA256 ${final_hash}")
file(REMOVE_RECURSE "${catalog}")
